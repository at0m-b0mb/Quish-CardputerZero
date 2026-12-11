/*
 * SPDX-License-Identifier: MIT
 */
#include "quish_ui.h"

#include "asset_manager.h"
#include "demo_codes.h"
#include "linux_input.h"
#include "logger.h"
#include "screenshot_service.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#ifndef QUISH_VERSION
#define QUISH_VERSION "0.1.0"
#endif

namespace view {

namespace {

constexpr int kRightX = 104;
constexpr int kRightW = 210;
constexpr int kRuleY = 25; /* the ledger rule under every screen title */

/* One line of text, unwrapped, in pixels. */
int text_width(const char* text, const lv_font_t* font, int letter_space) {
    lv_point_t size{};
    lv_text_get_size(&size, text, font, letter_space, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    return size.x;
}

bool is_up(uint32_t k, bool typing) {
    return k == LV_KEY_UP || (!typing && (k == 'f' || k == 'F'));
}
bool is_down(uint32_t k, bool typing) {
    return k == LV_KEY_DOWN || (!typing && (k == 'x' || k == 'X'));
}
bool is_left(uint32_t k, bool typing) {
    return k == LV_KEY_LEFT || (!typing && (k == 'z' || k == 'Z'));
}
bool is_right(uint32_t k, bool typing) {
    return k == LV_KEY_RIGHT || (!typing && (k == 'c' || k == 'C'));
}
bool is_enter(uint32_t k) {
    return k == LV_KEY_ENTER || k == '\r' || k == '\n';
}
bool is_char(uint32_t k, char c) {
    return k == static_cast<uint32_t>(c) || k == static_cast<uint32_t>(std::toupper(c));
}

std::string upper(const char* s) {
    std::string out(s ? s : "");
    for (auto& c : out) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return out;
}

/* The raw text with a Wi-Fi password masked, for anything drawn by default. */
std::string masked_raw(const QsPayload& p, bool reveal) {
    std::string raw(p.raw, p.raw_len);
    if (p.kind == QsKindWifi && p.wifi_password[0] && !reveal) {
        const std::string pw(p.wifi_password);
        /* The password appears escaped in the raw text; mask whatever follows P: */
        for (size_t i = 0; i + 2 <= raw.size(); i++) {
            const bool at_field = (i == 5 || (i > 0 && raw[i - 1] == ';'));
            if (at_field && (raw[i] == 'P' || raw[i] == 'p') && raw[i + 1] == ':') {
                size_t j = i + 2;
                while (j < raw.size() && raw[j] != ';') {
                    if (raw[j] == '\\' && j + 1 < raw.size()) raw[j++] = '*';
                    raw[j++] = '*';
                }
            }
        }
    }
    for (auto& c : raw) {
        if (static_cast<unsigned char>(c) < 0x20 && c != '\n') c = ' ';
    }
    return raw;
}

void no_scroll(lv_obj_t* o) {
    lv_obj_clear_flag(o, LV_OBJ_FLAG_SCROLLABLE);
}

} // namespace

QuishUi::QuishUi(app::AssetManager& assets, platform::CameraSource& camera, int theme, int camera_orientation)
    : assets_(assets), camera_(camera), theme_(theme), orientation_(camera_orientation) {
    fonts_ = load_fonts(assets_);
    pal_ = palette(theme_);
    canvas_buf_.assign(platform::kPreviewWidth * platform::kPreviewHeight, 0xFF000000u);
    camera_.set_orientation(orientation_);
}

QuishUi::~QuishUi() {
    platform::clear_global_key_listener(key_listener, this);
    if (camera_timer_) lv_timer_delete(camera_timer_);
    if (toast_timer_) lv_timer_delete(toast_timer_);
    if (shot_timer_) lv_timer_delete(shot_timer_);
    lv_async_call_cancel(rebuild_async, this);
    camera_.stop();
}

void QuishUi::start() {
    screen_ = lv_obj_create(nullptr);
    lv_obj_remove_style_all(screen_);
    lv_obj_set_size(screen_, kScreenWidth, kScreenHeight);
    no_scroll(screen_);
    lv_screen_load(screen_);
    platform::set_global_key_listener(key_listener, this);
    /* a little faster than the camera's 30 fps, so no frame waits long */
    camera_timer_ = lv_timer_create(camera_timer_cb, 25, this);
    go(Page::Scan);
}

/* ------------------------------------------------------------ navigation */

void QuishUi::go(Page page) {
    /* Leaving the scan screen pauses the camera rather than stopping it: it
     * takes ~1.7 s to start, and coming back should be instant. */
    if (page_ == Page::Scan && page != Page::Scan) {
        camera_.set_active(false);
        left_scan_tick_ = lv_tick_get();
    }
    if (page == Page::Scan && (page_ != Page::Scan || !camera_.running())) {
        last_seq_ = camera_.result_sequence();
        resumed_tick_ = lv_tick_get();
        camera_.set_active(true);
        camera_error_.clear();
        if (!camera_.start(camera_error_)) LOG_INFO("camera: {}", camera_error_);
    }
    /* the online check belongs to the code on screen; leaving it stops it */
    if (page != Page::Ask && page != Page::Online && page != Page::Found && page != Page::Verdict) probe_.cancel();
    page_ = page;
    if (!rebuild_pending_) {
        rebuild_pending_ = true;
        lv_async_call(rebuild_async, this);
    }
}

void QuishUi::rebuild_async(void* self) {
    static_cast<QuishUi*>(self)->rebuild();
}

void QuishUi::rebuild() {
    rebuild_pending_ = false;
    pal_ = palette(theme_);
    canvas_ = status_ = fps_ = scroll_ = warm_ = nullptr;
    sight_.clear();
    shown_status_.clear();
    shown_fps_.clear();
    lv_obj_clean(screen_);
    lv_obj_set_style_bg_color(screen_, pal_.paper, 0);
    lv_obj_set_style_bg_opa(screen_, LV_OPA_COVER, 0);
    switch (page_) {
        case Page::Scan: build_scan(screen_); break;
        case Page::Verdict: build_verdict(screen_); break;
        case Page::Why: build_why(screen_); break;
        case Page::Detail: build_detail(screen_); break;
        case Page::Raw: build_raw(screen_); break;
        case Page::Type: build_type(screen_); break;
        case Page::About: build_about(screen_); break;
        case Page::Ask: build_ask(screen_); break;
        case Page::Online: build_online(screen_); break;
        case Page::Found: build_found(screen_); break;
    }
}

bool QuishUi::key_listener(uint32_t key, const char*, bool long_pressed, void* user) {
    return static_cast<QuishUi*>(user)->on_key(key, long_pressed);
}

bool QuishUi::on_key(uint32_t k, bool long_pressed) {
    const bool typing = page_ == Page::Type;

    if (k == platform::kKeyPrintScreen) {
        if (!long_pressed) {
            const auto r = platform::screenshot::capture_active_screen();
            toast(r.success ? "Saved " + r.path : "Screenshot failed: " + r.error);
        }
        return true;
    }
    if (k == platform::kKeyHelp) {
        if (!long_pressed) go(Page::About);
        return true;
    }

    if (k == LV_KEY_ESC) {
        if (page_ == Page::Scan) {
            if (long_pressed) {
                quit_ = true;
            } else {
                toast("Hold Esc to quit");
            }
            return true;
        }
        if (long_pressed) return true;
        switch (page_) {
            case Page::Detail: go(Page::Why); break;
            case Page::Why: go(Page::Verdict); break;
            case Page::Raw: go(back_from_raw_); break;
            case Page::Ask: go(Page::Verdict); break;
            case Page::Online: go(Page::Verdict); break;
            case Page::Found: go(Page::Online); break;
            default: go(Page::Scan); break;
        }
        return true;
    }
    if (long_pressed) return true;

    if (typing) {
        if (is_enter(k)) {
            if (!typed_.empty()) load_typed();
        } else if (k == LV_KEY_BACKSPACE || k == LV_KEY_DEL) {
            if (!typed_.empty()) typed_.pop_back();
            rebuild();
        } else if (k >= 32 && k <= 126 && typed_.size() < 400) {
            typed_.push_back(static_cast<char>(k));
            rebuild();
        }
        return true;
    }

    if (is_char(k, 'l')) {
        theme_ = (theme_ + 1) % theme_count();
        toast(std::string(theme_name(theme_)));
        go(page_);
        return true;
    }

    switch (page_) {
        case Page::Scan:
            if (is_char(k, 'd')) run_demo(next_demo_++);
            else if (is_char(k, 't')) go(Page::Type);
            else if (is_char(k, 'i')) go(Page::About);
            else if (is_char(k, 'o')) turn_camera();
            return true;

        case Page::Verdict:
            if (is_enter(k) && result().graded) {
                why_sel_ = 0;
                go(Page::Why);
            } else if (is_char(k, 'r')) {
                back_from_raw_ = Page::Verdict;
                show_password_ = false;
                go(Page::Raw);
            } else if (count_ > 1 && (is_right(k, false) || is_char(k, 'n'))) {
                current_ = static_cast<uint8_t>((current_ + 1) % count_);
                go(Page::Verdict);
            } else if (count_ > 1 && is_left(k, false)) {
                current_ = static_cast<uint8_t>((current_ + count_ - 1) % count_);
                go(Page::Verdict);
            } else if (is_char(k, 'o') && can_check_online()) {
                go(Page::Ask);
            } else if (is_char(k, 'd')) {
                run_demo(next_demo_++);
            }
            return true;

        case Page::Ask:
            if (is_enter(k)) start_online();
            return true;

        case Page::Online:
            if (is_enter(k) && web_done_) {
                if (web_.reached || web_.find_count > 1) go(Page::Found);
                else start_online(); /* nothing came back: try again */
            }
            return true;

        case Page::Found:
            if (is_up(k, false) && scroll_) lv_obj_scroll_by_bounded(scroll_, 0, 24, LV_ANIM_OFF);
            else if (is_down(k, false) && scroll_) lv_obj_scroll_by_bounded(scroll_, 0, -24, LV_ANIM_OFF);
            return true;

        case Page::Why:
            if (is_up(k, false) && why_sel_ > 0) {
                why_sel_--;
                rebuild();
            } else if (is_down(k, false) && why_sel_ + 1 < why_rows_) {
                why_sel_++;
                rebuild();
            } else if (is_enter(k) && why_rows_ > 0) {
                go(Page::Detail);
            }
            return true;

        case Page::Detail:
            if (is_up(k, false) && scroll_) lv_obj_scroll_by_bounded(scroll_, 0, 24, LV_ANIM_OFF);
            else if (is_down(k, false) && scroll_) lv_obj_scroll_by_bounded(scroll_, 0, -24, LV_ANIM_OFF);
            else if (is_left(k, false) && why_sel_ > 0) {
                why_sel_--;
                rebuild();
            } else if (is_right(k, false) && why_sel_ + 1 < why_rows_) {
                why_sel_++;
                rebuild();
            }
            return true;

        case Page::Raw:
        case Page::About:
            if (is_up(k, false) && scroll_) lv_obj_scroll_by_bounded(scroll_, 0, 24, LV_ANIM_OFF);
            else if (is_down(k, false) && scroll_) lv_obj_scroll_by_bounded(scroll_, 0, -24, LV_ANIM_OFF);
            else if (page_ == Page::Raw && is_char(k, 'p') && payload().kind == QsKindWifi) {
                show_password_ = !show_password_;
                rebuild();
            }
            return true;

        case Page::Type:
            return true;
    }
    return false;
}

/* ---------------------------------------------------------------- results */

void QuishUi::load_scan(const QsScan& scan, uint8_t codes_in_view, const char* demo_name) {
    count_ = 0;
    for (uint8_t i = 0; i < scan.count && i < QS_SCAN_MAX; i++) {
        qs_payload_parse(scan.code[i].data, scan.code[i].len, &payloads_[count_]);
        qs_grade(&payloads_[count_], codes_in_view, &results_[count_]);
        count_++;
    }
    if (count_ == 0) return;
    stamp_pending_ = true; /* a new grade is struck with the stamp */

    /* Worst first: if a sticker sits beside the real code, the sticker is
     * the one to see. Ungraded kinds sort after graded ones. */
    uint8_t order[QS_SCAN_MAX] = {0, 1, 2, 3};
    std::sort(order, order + count_, [&](uint8_t a, uint8_t b) {
        const auto& ra = results_[a];
        const auto& rb = results_[b];
        if (ra.graded != rb.graded) return ra.graded;
        /* A ceiling can hold both codes at the same score; the one that
         * was worse before it is the likelier sticker. */
        if (ra.v.score != rb.v.score) return ra.v.score < rb.v.score;
        return ra.v.raw_score < rb.v.raw_score;
    });
    QsPayload p2[QS_SCAN_MAX];
    QsResult r2[QS_SCAN_MAX];
    for (uint8_t i = 0; i < count_; i++) {
        p2[i] = payloads_[order[i]];
        r2[i] = results_[order[i]];
    }
    for (uint8_t i = 0; i < count_; i++) {
        payloads_[i] = p2[i];
        results_[i] = r2[i];
    }
    current_ = 0;
    codes_in_view_ = codes_in_view;
    demo_name_ = demo_name ? demo_name : "";
    LOG_INFO("read {} code(s), {} in view; first is {} {}", count_, codes_in_view,
             qs_kind_name(payloads_[0].kind), gk_grade_name(results_[0].v.grade));
    go(Page::Verdict);
}

void QuishUi::load_typed() {
    count_ = 1;
    current_ = 0;
    codes_in_view_ = 1;
    demo_name_ = "typed";
    qs_payload_parse(reinterpret_cast<const uint8_t*>(typed_.data()), typed_.size(), &payloads_[0]);
    qs_grade(&payloads_[0], 1, &results_[0]);
    go(Page::Verdict);
}

void QuishUi::run_demo(size_t index) {
    const DemoCode& demo = demo_at(index);
    std::vector<uint8_t> frame;
    if (!demo_render(demo, frame, platform::kCamWidth, platform::kCamHeight)) {
        toast("Demo code would not encode");
        return;
    }
    camera_.set_active(false); /* the camera's own reads are not mixed in */
    camera_.submit_frame(frame.data(), platform::kCamWidth, platform::kCamHeight);
    platform::CameraResult r;
    if (camera_.latest_result(last_seq_, r)) {
        last_seq_ = r.sequence;
        load_scan(r.scan, r.codes_in_view, demo.name);
    } else {
        toast("The demo code did not read back");
    }
}

/* ----------------------------------------------------------------- pieces */

lv_obj_t* QuishUi::label(lv_obj_t* parent, const lv_font_t* font, lv_color_t color, const char* text) {
    lv_obj_t* l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, color, 0);
    lv_label_set_text(l, text ? text : "");
    return l;
}

lv_obj_t* QuishUi::box(lv_obj_t* parent, int x, int y, int w, int h, lv_color_t color, lv_opa_t opa) {
    lv_obj_t* b = lv_obj_create(parent);
    lv_obj_remove_style_all(b);
    lv_obj_set_pos(b, x, y);
    lv_obj_set_size(b, w, h);
    lv_obj_set_style_bg_color(b, color, 0);
    lv_obj_set_style_bg_opa(b, opa, 0);
    no_scroll(b);
    return b;
}

/* The key line at the foot of every screen: each key drawn as a small cap,
 * so what to press is found by shape before it is read. On the scan screen
 * it is glass over the camera; elsewhere it sits on paper. */
void QuishUi::hint(lv_obj_t* root, const Keys& keys, bool glass) {
    /* The key bar: each key drawn as a small cap with its word beside it,
     * the pairs spread evenly across the whole width, centred both ways. */
    lv_obj_t* bar = box(root, 0, kScreenHeight - kHintHeight, kScreenWidth, kHintHeight, glass ? pal_.glass : pal_.paper,
                        glass ? LV_OPA_80 : LV_OPA_COVER);
    lv_obj_t* rule = box(bar, glass ? 0 : 6, 0, glass ? kScreenWidth : kScreenWidth - 12, 1, pal_.rule);
    lv_obj_add_flag(rule, LV_OBJ_FLAG_FLOATING); /* drawn, but not one of the row's items */
    lv_obj_set_flex_flow(bar, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(bar, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_top(bar, 1, 0); /* below the rule */
    for (const auto& [cap, what] : keys) {
        lv_obj_t* item = lv_obj_create(bar);
        lv_obj_remove_style_all(item);
        lv_obj_set_size(item, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
        lv_obj_set_flex_flow(item, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(item, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_column(item, 4, 0);
        no_scroll(item);

        /* a key seen from the front: a face on a darker body, 1 px of body
         * at the sides and top, 2 px at the bottom edge */
        lv_obj_t* body = lv_obj_create(item);
        lv_obj_remove_style_all(body);
        lv_obj_set_size(body, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
        lv_obj_set_style_bg_color(body, pal_.rule, 0);
        lv_obj_set_style_bg_opa(body, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(body, 4, 0);
        lv_obj_set_style_pad_left(body, 1, 0);
        lv_obj_set_style_pad_right(body, 1, 0);
        lv_obj_set_style_pad_top(body, 1, 0);
        lv_obj_set_style_pad_bottom(body, 2, 0);
        no_scroll(body);
        lv_obj_t* kc = lv_obj_create(body);
        lv_obj_remove_style_all(kc);
        lv_obj_set_size(kc, LV_SIZE_CONTENT, 12);
        lv_obj_set_style_min_width(kc, 13, 0);
        lv_obj_set_style_bg_color(kc, pal_.card, 0);
        lv_obj_set_style_bg_opa(kc, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(kc, 3, 0);
        lv_obj_set_style_pad_hor(kc, 3, 0);
        lv_obj_set_layout(kc, LV_LAYOUT_FLEX);
        lv_obj_set_flex_flow(kc, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(kc, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        no_scroll(kc);
        lv_obj_t* kl = label(kc, fonts_.label, pal_.ink, cap.c_str());
        lv_obj_set_style_text_align(kl, LV_TEXT_ALIGN_CENTER, 0);

        label(item, fonts_.small, pal_.ink2, what.c_str());
    }
}

void QuishUi::toast(const std::string& text) {
    if (toast_ && lv_obj_is_valid(toast_)) lv_obj_delete(toast_);
    toast_ = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(toast_);
    lv_obj_set_style_bg_color(toast_, pal_.invert_bg, 0);
    lv_obj_set_style_bg_opa(toast_, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(toast_, 3, 0);
    lv_obj_set_style_pad_hor(toast_, 8, 0);
    lv_obj_set_style_pad_ver(toast_, 4, 0);
    lv_obj_set_size(toast_, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_t* l = label(toast_, fonts_.small, pal_.invert_fg, text.c_str());
    lv_obj_set_style_max_width(l, kScreenWidth - 40, 0);
    lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_align(toast_, LV_ALIGN_BOTTOM_MID, 0, -22);
    if (toast_timer_) lv_timer_delete(toast_timer_);
    toast_timer_ = lv_timer_create(
        [](lv_timer_t* t) {
            auto* self = static_cast<QuishUi*>(lv_timer_get_user_data(t));
            if (self->toast_ && lv_obj_is_valid(self->toast_)) lv_obj_delete(self->toast_);
            self->toast_ = nullptr;
            self->toast_timer_ = nullptr;
            lv_timer_delete(t);
        },
        2600, this);
}

lv_color_t QuishUi::grade_color(GkGrade g) const {
    switch (g) {
        case GkGradeAPlus:
        case GkGradeA:
        case GkGradeB: return pal_.grade_ok;
        case GkGradeC: return pal_.grade_warn;
        case GkGradeD:
        case GkGradeF: return pal_.grade_bad;
        default: return pal_.ink3;
    }
}

lv_color_t QuishUi::grade_tint(GkGrade g) const {
    switch (g) {
        case GkGradeAPlus:
        case GkGradeA:
        case GkGradeB: return pal_.tint_ok;
        case GkGradeC: return pal_.tint_warn;
        case GkGradeD:
        case GkGradeF: return pal_.tint_bad;
        default: return pal_.card;
    }
}

/* The score rail: 0 to 100 in the grade bands, a mark where the score sits,
 * and -- when a ceiling held it down -- a ghost mark where it would have been
 * and the span between them. "Held at" made visible. */
void QuishUi::score_rail(lv_obj_t* parent, int x, int y, int w, const QsResult& r, bool letters) {
    struct Band {
        GkGrade g;
        const char* name;
    };
    static const Band bands[] = {
        {GkGradeF, "F"}, {GkGradeD, "D"}, {GkGradeC, "C"}, {GkGradeB, "B"}, {GkGradeA, "A"},
    };
    /* Five bands of equal width, so every letter has room; a score is placed
     * proportionally inside its own band. The engine's floors decide the
     * bands, so the rail and the grade can never disagree. */
    auto lo_of = [&](size_t i) { return i == 0 ? 0 : static_cast<int>(gk_grade_floor(bands[i].g)); };
    auto hi_of = [&](size_t i) { return i == 4 ? 100 : static_cast<int>(gk_grade_floor(bands[i + 1].g)); };
    const int bw = w / 5;
    auto at = [&](int score) {
        score = std::clamp(score, 0, 100);
        for (size_t i = 0; i < 5; i++) {
            const int lo = lo_of(i), hi = hi_of(i);
            if (score < hi || i == 4) {
                const int span = std::max(1, hi - lo);
                return x + static_cast<int>(i) * bw + ((score - lo) * (bw - 1)) / span;
            }
        }
        return x + w - 1;
    };
    for (size_t i = 0; i < 5; i++) {
        const int x0 = x + static_cast<int>(i) * bw + (i ? 1 : 0);
        const int x1 = x + static_cast<int>(i + 1) * bw;
        const bool here = r.graded && r.v.grade == bands[i].g;
        box(parent, x0, y, std::max(1, x1 - x0), 4, grade_color(bands[i].g), here ? LV_OPA_COVER : LV_OPA_30);
        if (letters) {
            lv_obj_t* l = label(parent, fonts_.label, here ? grade_color(bands[i].g) : pal_.ink3, bands[i].name);
            lv_obj_set_width(l, x1 - x0);
            lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
            lv_obj_set_pos(l, x0, y + 7);
        }
    }
    if (!r.graded) return;
    const int s = at(r.v.score);
    if (r.v.raw_score > r.v.score) {
        const int raw = at(r.v.raw_score);
        box(parent, s, y - 3, raw - s, 1, pal_.ink3);
        box(parent, raw - 1, y - 4, 2, 12, pal_.ink3, LV_OPA_70);
    }
    box(parent, s - 2, y - 5, 4, 14, pal_.ink);
}

/* ------------------------------------------------------------------- Scan */

namespace {
const char* orientation_words(int o) {
    switch (o) {
        case 0: return "Camera upright";
        case 1: return "Camera turned 180\xC2\xB0";
        case 2: return "Camera mirrored";
        default: return "Camera mirrored and turned";
    }
}
} // namespace

void QuishUi::build_scan(lv_obj_t* root) {
    /* The viewfinder is the whole screen. A camera picture is dark in both
     * themes, so before the first frame the ground is a warm near-black. */
    canvas_ = lv_canvas_create(root);
    lv_canvas_set_buffer(canvas_, canvas_buf_.data(), platform::kPreviewWidth, platform::kPreviewHeight,
                         LV_COLOR_FORMAT_XRGB8888);
    lv_obj_set_pos(canvas_, 0, 0);
    if (!camera_.running()) std::fill(canvas_buf_.begin(), canvas_buf_.end(), 0xFF141210u);
    last_frame_ = 0;

    const bool live = camera_error_.empty();

    /* The sight: four gold corners around the middle of the picture, each
     * with a dark keyline so it holds over a bright scene. */
    if (live) {
        /* Printer's crop marks: each corner of the reading square marked by
         * two short strokes standing just off it, along its edges, and a
         * hairline cross in the middle. Each stroke has a dark keyline so it
         * holds over a bright scene. See docs/UI.md, "Crop marks". */
        constexpr int kSide = 100;
        constexpr int kGap = 3;
        constexpr int kLen = 11;
        constexpr int kW = 2;
        const int top = 22;
        const int bottom = kScreenHeight - kHintHeight;
        const int x0 = (kScreenWidth - kSide) / 2;
        const int y0 = top + (bottom - top - kSide) / 2;
        const int x1 = x0 + kSide;
        const int y1 = y0 + kSide;
        auto stroke = [&](int x, int y, int w, int h) {
            box(root, x - 1, y - 1, w + 2, h + 2, lv_color_black(), LV_OPA_40);
            sight_.push_back(box(root, x, y, w, h, pal_.shine));
        };
        /* (cx, cy) a corner; sx, sy point outward from the square */
        auto marks = [&](int cx, int cy, int sx, int sy) {
            const int hx = sx < 0 ? cx - kGap - kLen : cx + kGap;
            const int vy = sy < 0 ? cy - kGap - kLen : cy + kGap;
            stroke(hx, cy - kW / 2, kLen, kW);
            stroke(cx - kW / 2, vy, kW, kLen);
        };
        marks(x0, y0, -1, -1);
        marks(x1, y0, 1, -1);
        marks(x0, y1, -1, 1);
        marks(x1, y1, 1, 1);
        const int mx = x0 + kSide / 2;
        const int my = y0 + kSide / 2;
        box(root, mx - 5, my - 1, 11, 3, lv_color_black(), LV_OPA_30);
        box(root, mx - 1, my - 5, 3, 11, lv_color_black(), LV_OPA_30);
        sight_.push_back(box(root, mx - 4, my, 9, 1, pal_.shine, LV_OPA_80));
        sight_.push_back(box(root, mx, my - 4, 1, 9, pal_.shine, LV_OPA_80));
    }

    /* the top bar, glass over the picture: wordmark left, camera right */
    lv_obj_t* bar = box(root, 0, 0, kScreenWidth, 22, pal_.glass, LV_OPA_80);
    box(bar, 0, 21, kScreenWidth, 1, pal_.rule);
    lv_obj_t* mark = label(bar, fonts_.brand, pal_.ink, "Quish");
    lv_obj_set_pos(mark, 8, 1);
    box(bar, 58, 7, 2, 9, pal_.shine);
    status_ = label(bar, fonts_.small, pal_.ink2, "");
    lv_obj_set_pos(status_, 66, 4);
    fps_ = label(bar, fonts_.code, pal_.ink3, "");
    lv_obj_align(fps_, LV_ALIGN_TOP_RIGHT, -8, 4);
    lv_label_set_text(status_, live ? camera_.status().c_str() : "No camera");

    if (live && camera_.warming()) {
        /* The camera takes a moment to wake. Say so quietly in the sight,
         * and let its corners breathe until the first frame arrives. */
        warm_ = box(root, 0, 0, 132, 22, pal_.glass, LV_OPA_80);
        lv_obj_set_style_radius(warm_, 11, 0);
        lv_obj_t* wl = label(warm_, fonts_.small, pal_.ink, "Waking the camera");
        lv_obj_center(wl);
        lv_obj_align(warm_, LV_ALIGN_CENTER, 0, 2);
        for (lv_obj_t* s : sight_) {
            lv_anim_t a;
            lv_anim_init(&a);
            lv_anim_set_var(&a, s);
            lv_anim_set_values(&a, LV_OPA_30, LV_OPA_COVER);
            lv_anim_set_duration(&a, 700);
            lv_anim_set_playback_duration(&a, 700);
            lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
            lv_anim_set_path_cb(&a, lv_anim_path_ease_in_out);
            lv_anim_set_exec_cb(&a, [](void* o, int32_t v) {
                lv_obj_set_style_opa(static_cast<lv_obj_t*>(o), static_cast<lv_opa_t>(v), 0);
            });
            lv_anim_start(&a);
        }
    }

    if (!live) {
        /* say why, in the middle of the picture, and what to do instead */
        lv_obj_t* card = box(root, 40, 46, kScreenWidth - 80, 74, pal_.glass, LV_OPA_90);
        lv_obj_set_style_radius(card, 4, 0);
        lv_obj_set_style_pad_all(card, 8, 0);
        lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_style_pad_row(card, 3, 0);
        lv_obj_t* h = label(card, fonts_.action, pal_.ink, "Nothing to look through");
        (void)h;
        lv_obj_t* m = label(card, fonts_.small, pal_.ink2, camera_error_.c_str());
        lv_obj_set_width(m, LV_PCT(100));
        lv_label_set_long_mode(m, LV_LABEL_LONG_MODE_WRAP);
    }

    hint(root, {{"D", "demo"}, {"T", "type"}, {"O", "turn"}, {"I", "about"}, {"L", "theme"}}, true);
}

void QuishUi::turn_camera() {
    orientation_ = (orientation_ + 1) % platform::kOrientationCount;
    camera_.stop();
    camera_.set_orientation(orientation_);
    camera_error_.clear();
    if (!camera_.start(camera_error_)) LOG_INFO("camera: {}", camera_error_);
    toast(orientation_words(orientation_));
    rebuild();
}

void QuishUi::camera_timer_cb(lv_timer_t* t) {
    auto* self = static_cast<QuishUi*>(lv_timer_get_user_data(t));
    self->poll_online();
    self->poll_camera();
}

void QuishUi::paint_preview(const std::vector<uint32_t>& rgb) {
    if (rgb.size() != canvas_buf_.size()) return;
    std::memcpy(canvas_buf_.data(), rgb.data(), rgb.size() * sizeof(uint32_t));
    if (canvas_) lv_obj_invalidate(canvas_);
}

void QuishUi::set_text_if(lv_obj_t* l, std::string& shown, const std::string& text) {
    /* setting a label re-renders it, and with it the picture behind it */
    if (!l || shown == text) return;
    shown = text;
    lv_label_set_text(l, text.c_str());
}

void QuishUi::end_warm_up() {
    if (warm_) {
        lv_obj_delete(warm_);
        warm_ = nullptr;
    }
    for (lv_obj_t* s : sight_) {
        lv_anim_delete(s, nullptr);
        lv_obj_set_style_opa(s, LV_OPA_COVER, 0);
    }
}

void QuishUi::poll_camera() {
    if (page_ != Page::Scan) {
        /* a minute away from the scan screen: let the camera rest */
        if (camera_.running() && lv_tick_elaps(left_scan_tick_) > 60000) camera_.stop();
        return;
    }
    if (rebuild_pending_) return;
    if (warm_ && !camera_.warming()) end_warm_up();
    if (const int ms = camera_.first_frame_ms(); ms >= 0 && ms != logged_first_ms_) {
        logged_first_ms_ = ms;
        LOG_INFO("camera: first frame {} ms after start", ms);
    }
    if (camera_.running() && camera_.fps() > 0.5F && lv_tick_elaps(fps_log_tick_) >= 10000) {
        fps_log_tick_ = lv_tick_get();
        LOG_INFO("camera: {:.1f} fps", static_cast<double>(camera_.fps()));
    }
    uint32_t frame = last_frame_;
    if (camera_.running() && camera_.latest_preview(last_frame_, preview_tmp_, frame)) {
        last_frame_ = frame;
        paint_preview(preview_tmp_);
    }
    if (camera_error_.empty()) set_text_if(status_, shown_status_, camera_.status());
    char buf[32] = "";
    if (camera_.running() && camera_.fps() > 0.5F) {
        std::snprintf(buf, sizeof(buf), "%.0f fps", static_cast<double>(camera_.fps()));
    }
    set_text_if(fps_, shown_fps_, buf);
    platform::CameraResult r;
    if (camera_.latest_result(last_seq_, r)) {
        last_seq_ = r.sequence;
        std::string codes;
        for (uint8_t i = 0; i < r.scan.count && i < QS_SCAN_MAX; i++) {
            codes.append(reinterpret_cast<const char*>(r.scan.code[i].data), r.scan.code[i].len);
            codes.push_back('\0');
        }
        if (codes == last_codes_ && lv_tick_elaps(resumed_tick_) < 3000) return;
        last_codes_ = codes;
        load_scan(r.scan, r.codes_in_view, nullptr);
    }
}

/* ---------------------------------------------------------------- Verdict */

/* The hallmark: a cartouche with its corners cut at 45 degrees and a
 * hairline inner border, drawn with smooth edges into a small canvas because
 * LVGL has no cut-corner shape. See docs/UI.md, "The hallmark". */
lv_obj_t* QuishUi::hallmark(lv_obj_t* parent, int x, int y, int w, int h, lv_color_t fill, lv_color_t line) {
    constexpr float kCut = 10.0F; /* the chamfer, in pixels */
    constexpr float kInset = 3.0F; /* where the inner line runs */
    constexpr float kLineOpa = 0.55F;
    constexpr float kDiag = 0.70710678F;
    hallmark_buf_.assign(static_cast<size_t>(w) * h, 0);
    const lv_color32_t f = lv_color_to_32(fill, LV_OPA_COVER);
    const lv_color32_t l = lv_color_to_32(line, LV_OPA_COVER);
    auto cov = [](float d) { return d + 0.5F < 0 ? 0.0F : (d + 0.5F > 1 ? 1.0F : d + 0.5F); };
    for (int py = 0; py < h; py++) {
        for (int px = 0; px < w; px++) {
            const float fx = px + 0.5F, fy = py + 0.5F;
            const float rx = w - fx, ry = h - fy;
            float d = std::min(std::min(fx, rx), std::min(fy, ry));
            d = std::min(d, (fx + fy - kCut) * kDiag);
            d = std::min(d, (rx + fy - kCut) * kDiag);
            d = std::min(d, (fx + ry - kCut) * kDiag);
            d = std::min(d, (rx + ry - kCut) * kDiag);
            const float a = cov(d);
            if (a <= 0) continue;
            const float ring = (cov(d - kInset) - cov(d - kInset - 1.0F)) * kLineOpa;
            const auto mix = [&](uint8_t fc, uint8_t lc) {
                return static_cast<uint32_t>(fc + (lc - fc) * ring + 0.5F);
            };
            hallmark_buf_[static_cast<size_t>(py) * w + px] =
                (static_cast<uint32_t>(a * 255 + 0.5F) << 24) | (mix(f.red, l.red) << 16) | (mix(f.green, l.green) << 8) |
                mix(f.blue, l.blue);
        }
    }
    lv_obj_t* cv = lv_canvas_create(parent);
    lv_canvas_set_buffer(cv, hallmark_buf_.data(), w, h, LV_COLOR_FORMAT_ARGB8888);
    lv_obj_set_pos(cv, x, y);
    return cv;
}

/* The ticket stub: a card with a perforated top edge and a half-round
 * notch at each end of the perforation. See docs/UI.md, "The ticket stub". */
void QuishUi::stub(lv_obj_t* root, int y, int h) {
    lv_obj_t* card = box(root, 6, y, kScreenWidth - 12, h, pal_.card);
    lv_obj_set_style_radius(card, 6, 0);
    for (int x = 16; x < kScreenWidth - 16; x += 4) box(root, x, y + 3, 2, 1, pal_.rule);
    for (int side : {6, kScreenWidth - 6}) {
        lv_obj_t* n = box(root, side - 4, y - 1, 8, 8, pal_.paper);
        lv_obj_set_style_radius(n, LV_RADIUS_CIRCLE, 0);
    }
}

/* A screen title standing on its ledger rule: 2 px, a gap, then 1 px.
 * See docs/UI.md, "Ledger rules". */
lv_obj_t* QuishUi::title(lv_obj_t* root, const char* text, lv_color_t color) {
    lv_obj_t* t = label(root, fonts_.title, color, text);
    lv_obj_set_pos(t, 8, 0);
    box(root, 8, kRuleY, kScreenWidth - 16, 2, pal_.brass);
    box(root, 8, kRuleY + 4, kScreenWidth - 16, 1, pal_.brass);
    return t;
}

/* The grade seal: the letter on its grade's tint, the verdict word, the
 * score rail, and a foot line under it. Shared by the verdict and the online
 * result, so the two always read the same way. */
void QuishUi::seal(lv_obj_t* root, const QsResult& r, const char* foot) {
    const lv_color_t gc = r.graded ? grade_color(r.v.grade) : pal_.ink3;
    /* left: the grade seal -- the letter on its own tint, the verdict word,
     * and the rail that shows where the score sits and what held it */
    constexpr int kSealW = 90;
    constexpr int kSealH = 106;
    lv_obj_t* seal = hallmark(root, 6, 6, kSealW, kSealH, r.graded ? grade_tint(r.v.grade) : pal_.card, gc);
    if (stamp_pending_) {
        /* the stamp: struck once, when the grade is new */
        stamp_pending_ = false;
        lv_obj_set_style_transform_pivot_x(seal, kSealW / 2, 0);
        lv_obj_set_style_transform_pivot_y(seal, kSealH / 2, 0);
        lv_anim_t a;
        lv_anim_init(&a);
        lv_anim_set_var(&a, seal);
        lv_anim_set_values(&a, 0, 256);
        lv_anim_set_duration(&a, 180);
        lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
        lv_anim_set_exec_cb(&a, [](void* o, int32_t v) {
            auto* obj = static_cast<lv_obj_t*>(o);
            lv_obj_set_style_transform_scale(obj, 256 + (31 * (256 - v)) / 256, 0);
            lv_obj_set_style_opa(obj, static_cast<lv_opa_t>(v > 255 ? 255 : v), 0);
        });
        lv_anim_start(&a);
    }
    lv_obj_t* g = label(seal, fonts_.grade, gc, r.graded ? gk_grade_name(r.v.grade) : "-");
    lv_obj_set_width(g, kSealW);
    lv_obj_set_style_text_align(g, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(g, 0, -12);

    /* The word has 86px. Tracking goes first, then size: "WORTH A LOOK"
     * is the longest, and it must not touch the seal's edge. */
    const char* word = r.verdict_word;
    const lv_font_t* wf = fonts_.label;
    int track = 1;
    if (text_width(word, wf, track) > 86) track = 0;
    if (text_width(word, wf, track) > 86) wf = fonts_.small;
    lv_obj_t* w = label(seal, wf, gc, word);
    lv_obj_set_width(w, kSealW);
    lv_obj_set_style_text_align(w, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_letter_space(w, track, 0);
    lv_obj_set_pos(w, 0, 56);

    if (r.graded) {
        score_rail(seal, 10, 76, kSealW - 20, r, false);
        lv_obj_t* s = label(seal, fonts_.code, pal_.ink2, foot);
        lv_obj_set_width(s, kSealW);
        lv_obj_set_style_text_align(s, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_pos(s, 0, 88);
    }

}

/* The domain, inverted: the one thing that must be read whole, so it shrinks
 * before it is cut, and wraps rather than scrolling half out of view. */
void QuishUi::domain_box(lv_obj_t* root, const char* text, int y) {
    lv_obj_t* dbox = lv_obj_create(root);
    lv_obj_remove_style_all(dbox);
    lv_obj_set_style_bg_color(dbox, pal_.invert_bg, 0);
    lv_obj_set_style_bg_opa(dbox, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(dbox, 6, 0);
    lv_obj_set_style_pad_hor(dbox, 6, 0);
    lv_obj_set_style_pad_ver(dbox, 3, 0);
    lv_obj_set_size(dbox, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_pos(dbox, kRightX, y);
    /* The domain is the one thing on this screen that must be read whole,
     * so it shrinks before it is ever cut. Past the smallest size it wraps
     * onto a second line rather than scrolling half of itself out of view. */
    const int room = kRightW - 12;
    const lv_font_t* df = fonts_.domain;
    for (const lv_font_t* f : {fonts_.domain, fonts_.domain_small, fonts_.code}) {
        df = f;
        if (text_width(text, f, 0) <= room) break;
    }
    lv_obj_t* hl = label(dbox, df, pal_.invert_fg, text);
    if (text_width(text, df, 0) > room) {
        lv_obj_set_width(hl, room);
        lv_label_set_long_mode(hl, LV_LABEL_LONG_MODE_WRAP);
    }
    const int box_h = lv_font_get_line_height(fonts_.domain) + 6;
    lv_obj_set_style_min_height(dbox, box_h, 0);
    lv_obj_set_style_flex_flow(dbox, LV_FLEX_FLOW_COLUMN, 0);
    lv_obj_set_layout(dbox, LV_LAYOUT_FLEX);
    lv_obj_set_style_flex_main_place(dbox, LV_FLEX_ALIGN_CENTER, 0);

}

void QuishUi::build_verdict(lv_obj_t* root) {
    if (count_ == 0) {
        page_ = Page::Scan;
        build_scan(root);
        return;
    }
    const QsPayload& p = payload();
    const QsResult& r = result();
    const lv_color_t gc = r.graded ? grade_color(r.v.grade) : pal_.ink3;

    {
        char foot[32] = "";
        if (r.graded) {
            if (r.v.raw_score > r.v.score) std::snprintf(foot, sizeof(foot), "%u, held", r.v.score);
            else std::snprintf(foot, sizeof(foot), "%u / 100", r.v.score);
        }
        seal(root, r, foot);
    }

    /* right: where it goes, and what to do */
    std::string lead = upper(r.lead);
    if (!demo_name_.empty()) lead = (demo_name_ == "typed" ? "TYPED  " : "DEMO  ") + lead;
    lv_obj_t* l = label(root, fonts_.label, pal_.brass, lead.c_str());
    lv_obj_set_style_text_letter_space(l, 1, 0);
    lv_obj_set_width(l, kRightW);
    lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_pos(l, kRightX, 6);

    domain_box(root, r.headline, 20);

    if (r.subline[0]) {
        lv_obj_t* sub = label(root, fonts_.code, pal_.ink2, r.subline);
        lv_obj_set_width(sub, kRightW);
        lv_label_set_long_mode(sub, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_pos(sub, kRightX, 50);
    }

    /* A typed link came from a message, not a code on a wall. */
    std::string action = r.action;
    if (demo_name_ == "typed") {
        const std::string tail = "Report the code.";
        const size_t at = action.find(tail);
        if (at != std::string::npos) action.replace(at, tail.size(), "Report the message.");
    }
    lv_obj_t* act = label(root, fonts_.action, pal_.ink, action.c_str());
    lv_obj_set_width(act, kRightW);
    lv_label_set_long_mode(act, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_pos(act, kRightX, 68);

    if (codes_in_view_ > 1 || count_ > 1) {
        char buf[64];
        if (count_ > 1) {
            std::snprintf(buf, sizeof(buf), "Code %u of %u in view", current_ + 1, count_);
        } else {
            std::snprintf(buf, sizeof(buf), "%u codes in view, 1 readable", codes_in_view_);
        }
        lv_obj_t* m = label(root, fonts_.small, pal_.brass, buf);
        lv_obj_set_pos(m, kRightX, 99);
    }

    /* the anatomy strip: the whole thing, dimmed, with only where it lands
     * in full ink -- the same offsets that decided the grade */
    /* The strip is mono, so a line holds an exact number of characters and
     * the breaks are made here rather than by LVGL -- which breaks at ':' and
     * '.', and drops the remainder of a long unbroken token entirely. */
    const lv_font_t* cf = fonts_.code;
    const int strip_w = kScreenWidth - 22;
    const int adv = std::max<int>(1, lv_font_get_glyph_width(cf, '0', 0));
    const size_t per_line = static_cast<size_t>(strip_w / adv);
    const size_t strip_max = per_line * 2;
    std::vector<std::pair<std::string, bool>> segs;
    if (p.has_url) {
        GkUrl u;
        gk_url_parse(p.url, 0, &u);
        GkUrlZones z;
        gk_url_zones(&u, &z);
        const std::string url(p.url);
        if (z.reg_len > 0 && z.reg_off + z.reg_len <= url.size()) {
            std::string pre = url.substr(0, z.reg_off);
            std::string reg = url.substr(z.reg_off, z.reg_len);
            std::string post = url.substr(z.reg_off + z.reg_len);
            /* never cut the part that matters: trim the ends instead */
            if (reg.size() > strip_max) reg = reg.substr(0, strip_max - 3) + "...";
            if (pre.size() + reg.size() + post.size() > strip_max) {
                const size_t room_left = strip_max - reg.size();
                const size_t pre_room = std::min(pre.size(), room_left / 2);
                if (pre.size() > pre_room) {
                    pre = pre_room > 3 ? "..." + pre.substr(pre.size() - (pre_room - 3)) : "";
                }
                const size_t post_room = room_left - pre.size();
                if (post.size() > post_room) post = post_room > 3 ? post.substr(0, post_room - 3) + "..." : "";
            }
            segs = {{pre, false}, {reg, true}, {post, false}};
        } else {
            segs = {{url.size() > strip_max ? url.substr(0, strip_max - 3) + "..." : url, false}};
        }
    } else {
        std::string raw = masked_raw(p, false);
        std::replace(raw.begin(), raw.end(), '\n', ' ');
        if (raw.size() > strip_max) raw = raw.substr(0, strip_max - 3) + "...";
        segs = {{raw, false}};
    }

    stub(root, 114, kScreenHeight - kHintHeight - 116);
    lv_obj_t* sg = lv_spangroup_create(root);
    lv_obj_set_width(sg, strip_w);
    lv_obj_set_height(sg, 2 * lv_font_get_line_height(cf) + 2);
    lv_obj_set_style_text_font(sg, cf, 0);
    lv_obj_set_style_text_color(sg, pal_.ink3, 0);
    lv_obj_set_style_text_line_space(sg, 1, 0);
    lv_obj_set_style_text_line_space(sg, 0, 0);
    lv_obj_set_pos(sg, 11, 120);
    size_t col = 0;
    for (auto& [text, strong] : segs) {
        std::string out;
        for (char ch : text) {
            if (col == per_line) {
                out += '\n';
                col = 0;
            }
            out += ch;
            col++;
        }
        if (out.empty()) continue;
        lv_span_t* s = lv_spangroup_add_span(sg);
        lv_span_set_text(s, out.c_str());
        if (strong) {
            lv_style_set_text_color(lv_span_get_style(s), pal_.ink);
            lv_style_set_text_decor(lv_span_get_style(s), LV_TEXT_DECOR_UNDERLINE);
        }
    }
    lv_spangroup_refresh(sg);

    Keys keys;
    if (r.graded) keys.push_back({"Enter", "why"});
    keys.push_back({"R", "raw"});
    if (can_check_online()) keys.push_back({"O", "online"});
    if (count_ > 1) keys.push_back({"C", "next code"});
    keys.push_back({"Esc", "scan"});
    hint(root, keys);
}

/* -------------------------------------------------------------------- Why */

void QuishUi::build_why(lv_obj_t* root) {
    const QsResult& r = result();
    char title[32];
    std::snprintf(title, sizeof(title), "Why %s", gk_grade_name(r.v.grade));
    this->title(root, title, grade_color(r.v.grade));

    char score[64];
    if (r.v.score < r.v.raw_score) {
        std::snprintf(score, sizeof(score), "%u of %u", r.v.score, r.v.raw_score);
    } else {
        std::snprintf(score, sizeof(score), "%u", r.v.score);
    }
    lv_obj_t* s = label(root, fonts_.code, pal_.ink2, score);
    lv_obj_set_width(s, 60);
    lv_obj_set_style_text_align(s, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_set_pos(s, 96, 6);
    score_rail(root, 164, 8, 148, r, true);

    why_rows_ = r.v.cap_count + r.v.find_count;
    why_sel_ = std::clamp(why_sel_, 0, std::max(0, why_rows_ - 1));

    /* a grouped list: one rounded card, hairlines between rows, the
     * selected row lifted with the accent tick */
    constexpr int kTop = 34;
    constexpr int kRow = 19;
    constexpr int kVisible = 6;
    const int first = std::clamp(why_sel_ - kVisible + 2, 0, std::max(0, why_rows_ - kVisible));
    const int shown = std::min(kVisible, std::max(1, why_rows_ - first));
    lv_obj_t* list = box(root, 6, kTop, kScreenWidth - 12, shown * kRow, pal_.card);
    lv_obj_set_style_radius(list, 8, 0);
    lv_obj_set_style_clip_corner(list, true, 0);
    for (int i = first; i < why_rows_ && i < first + kVisible; i++) {
        const int y = (i - first) * kRow;
        const bool cap = i < r.v.cap_count;
        const bool sel = i == why_sel_;
        if (sel) {
            box(list, 0, y, kScreenWidth - 12, kRow, pal_.rule, LV_OPA_50);
            box(list, 0, y + 3, 3, kRow - 6, pal_.shine);
        }
        if (i > first) box(list, 24, y, kScreenWidth - 36, 1, pal_.rule);
        const char* text;
        char right[24];
        lv_color_t rc = pal_.ink2;
        if (cap) {
            const GkCapId c = r.v.caps[i];
            text = gk_cap_label(c);
            std::snprintf(right, sizeof(right), "max %u", gk_cap_value(c));
            rc = pal_.brass;
        } else {
            const GkFinding& f = r.v.find[i - r.v.cap_count];
            text = gk_signal_info(f.id)->label;
            if (f.points) std::snprintf(right, sizeof(right), "-%u", f.points);
            else std::snprintf(right, sizeof(right), "note");
            if (!f.points) rc = pal_.ink3;
        }
        /* numbered in the margin, like a ledger's entries */
        char num[8];
        std::snprintf(num, sizeof(num), "%d", i + 1);
        lv_obj_t* nl = label(list, fonts_.code, sel ? pal_.brass : pal_.ink3, num);
        lv_obj_set_width(nl, 14);
        lv_obj_set_style_text_align(nl, LV_TEXT_ALIGN_RIGHT, 0);
        lv_obj_set_pos(nl, 4, y + 4);
        lv_obj_t* lt = label(list, fonts_.body, cap ? pal_.brass : pal_.ink, text);
        lv_obj_set_size(lt, 206, lv_font_get_line_height(fonts_.body));
        lv_label_set_long_mode(lt, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_pos(lt, 24, y + 3);
        lv_obj_t* rt = label(list, fonts_.code, rc, right);
        lv_obj_align(rt, LV_ALIGN_TOP_RIGHT, sel ? -20 : -10, y + 4);
        if (sel) {
            lv_obj_t* chev = label(list, fonts_.body, pal_.ink3, "\xE2\x80\xBA"); /* › */
            lv_obj_align(chev, LV_ALIGN_TOP_RIGHT, -9, y + 2);
        }
    }
    if (why_rows_ == 0) {
        lv_obj_t* n = label(list, fonts_.body, pal_.ink2, "Nothing counted against it.");
        lv_obj_set_pos(n, 12, 3);
    }
    if (r.v.find_total > r.v.find_count) {
        char more[48];
        std::snprintf(more, sizeof(more), "+%u more not shown", r.v.find_total - r.v.find_count);
        lv_obj_t* m = label(root, fonts_.small, pal_.ink3, more);
        lv_obj_set_pos(m, 12, kTop + shown * kRow + 2);
    }
    hint(root, {{"F", "up"}, {"X", "down"}, {"Enter", "read"}, {"Esc", "back"}});
}

/* ----------------------------------------------------------------- Detail */

void QuishUi::build_detail(lv_obj_t* root) {
    const QsResult& r = result();
    const bool cap = why_sel_ < r.v.cap_count;
    std::string title, kicker, evidence, what, why, advice;
    if (cap) {
        const GkCapId c = r.v.caps[why_sel_];
        title = gk_cap_label(c);
        char k[48];
        std::snprintf(k, sizeof(k), "CEILING  AT MOST %u", gk_cap_value(c));
        kicker = k;
        why = gk_cap_reason(c);
    } else {
        const GkFinding& f = r.v.find[why_sel_ - r.v.cap_count];
        const GkSignalInfo* info = gk_signal_info(f.id);
        title = info->label;
        char k[64];
        if (f.points) std::snprintf(k, sizeof(k), "%s  -%u", upper(gk_family_name(info->family)).c_str(), f.points);
        else std::snprintf(k, sizeof(k), "%s", upper(gk_family_name(info->family)).c_str());
        kicker = k;
        evidence = f.evidence;
        what = info->what;
        why = info->why;
        advice = info->advice;
    }

    lv_obj_t* t = this->title(root, title.c_str(), pal_.ink);
    lv_obj_set_size(t, kScreenWidth - 16, lv_font_get_line_height(fonts_.title));
    lv_label_set_long_mode(t, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_t* kk = label(root, fonts_.label, pal_.brass, kicker.c_str());
    lv_obj_set_style_text_letter_space(kk, 1, 0);
    lv_obj_set_pos(kk, 8, 33);

    scroll_ = lv_obj_create(root);
    lv_obj_remove_style_all(scroll_);
    lv_obj_set_pos(scroll_, 6, 47);
    lv_obj_set_size(scroll_, kScreenWidth - 12, kScreenHeight - kHintHeight - 51);
    lv_obj_set_style_bg_color(scroll_, pal_.card, 0);
    lv_obj_set_style_bg_opa(scroll_, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(scroll_, 8, 0);
    lv_obj_set_style_pad_hor(scroll_, 8, 0);
    lv_obj_set_style_pad_ver(scroll_, 6, 0);
    lv_obj_set_flex_flow(scroll_, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(scroll_, 4, 0);
    lv_obj_set_scrollbar_mode(scroll_, LV_SCROLLBAR_MODE_OFF);
    auto para = [&](const std::string& text, const lv_font_t* font, lv_color_t color) {
        if (text.empty()) return;
        lv_obj_t* l = label(scroll_, font, color, text.c_str());
        lv_obj_set_width(l, LV_PCT(100));
        lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_WRAP);
    };
    para(evidence, fonts_.code, pal_.ink);
    para(what, fonts_.body, pal_.ink);
    para(why, fonts_.small, pal_.ink2);
    para(advice, fonts_.small, pal_.brass);

    hint(root, {{"F", "up"}, {"X", "down"}, {"Z", "previous"}, {"C", "next"}, {"Esc", "back"}});
}

/* -------------------------------------------------------------------- Raw */

void QuishUi::build_raw(lv_obj_t* root) {
    const QsPayload& p = payload();
    std::string head = "WHAT THE CODE SAYS  " + upper(qs_kind_name(p.kind));
    lv_obj_t* l = label(root, fonts_.label, pal_.brass, head.c_str());
    lv_obj_set_style_text_letter_space(l, 1, 0);
    lv_obj_set_pos(l, 8, 6);

    scroll_ = lv_obj_create(root);
    lv_obj_remove_style_all(scroll_);
    lv_obj_set_pos(scroll_, 6, 22);
    lv_obj_set_size(scroll_, kScreenWidth - 12, kScreenHeight - kHintHeight - 26);
    lv_obj_set_style_bg_color(scroll_, pal_.card, 0);
    lv_obj_set_style_bg_opa(scroll_, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(scroll_, 8, 0);
    lv_obj_set_style_pad_hor(scroll_, 8, 0);
    lv_obj_set_style_pad_ver(scroll_, 6, 0);
    lv_obj_set_scrollbar_mode(scroll_, LV_SCROLLBAR_MODE_OFF);

    std::string text = masked_raw(p, show_password_);
    if (p.kind == QsKindOtp) text += "\n\n(The secret is masked. Quish never shows a two-factor seed.)";
    if (p.raw_truncated) text += "\n\n(Longer than Quish keeps; the rest was not read.)";
    if (p.raw_binary) text += "\n\n(Contains control bytes, shown as spaces.)";
    lv_obj_t* body = label(scroll_, fonts_.code, pal_.ink, text.c_str());
    lv_obj_set_width(body, LV_PCT(100));
    lv_label_set_long_mode(body, LV_LABEL_LONG_MODE_WRAP);

    Keys keys = {{"F", "up"}, {"X", "down"}};
    if (p.kind == QsKindWifi && p.wifi_password[0]) keys.push_back({"P", show_password_ ? "hide password" : "show password"});
    keys.push_back({"Esc", "back"});
    hint(root, keys);
}

/* ------------------------------------------------------------------- Type */

void QuishUi::build_type(lv_obj_t* root) {
    title(root, "Check a link", pal_.ink);
    lv_obj_t* s = label(root, fonts_.small, pal_.ink2, "Type what a sign, text or email asked you to open.");
    lv_obj_set_width(s, kScreenWidth - 16);
    lv_label_set_long_mode(s, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_pos(s, 8, 33);

    lv_obj_t* box = lv_obj_create(root);
    lv_obj_remove_style_all(box);
    lv_obj_set_pos(box, 8, 51);
    lv_obj_set_size(box, kScreenWidth - 16, 94);
    lv_obj_set_style_bg_color(box, pal_.card, 0);
    lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(box, pal_.shine, 0);
    lv_obj_set_style_border_width(box, 1, 0);
    lv_obj_set_style_radius(box, 8, 0);
    lv_obj_set_style_pad_all(box, 8, 0);
    no_scroll(box);
    const std::string shown = typed_.empty() ? std::string("_") : typed_ + "_";
    lv_obj_t* in = label(box, fonts_.code, typed_.empty() ? pal_.ink3 : pal_.ink, shown.c_str());
    lv_obj_set_width(in, LV_PCT(100));
    lv_label_set_long_mode(in, LV_LABEL_LONG_MODE_WRAP);

    hint(root, {{"Enter", "check"}, {"Del", "delete"}, {"Esc", "back"}});
}

/* ------------------------------------------------------------------ About */

void QuishUi::build_about(lv_obj_t* root) {
    scroll_ = lv_obj_create(root);
    lv_obj_remove_style_all(scroll_);
    lv_obj_set_pos(scroll_, 8, 0);
    lv_obj_set_size(scroll_, kScreenWidth - 16, kScreenHeight - kHintHeight - 2);
    lv_obj_set_flex_flow(scroll_, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(scroll_, 5, 0);
    lv_obj_set_scrollbar_mode(scroll_, LV_SCROLLBAR_MODE_OFF);

    auto para = [&](const char* text, const lv_font_t* font, lv_color_t color) {
        lv_obj_t* l = label(scroll_, font, color, text);
        lv_obj_set_width(l, LV_PCT(100));
        lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_WRAP);
        return l;
    };
    para("Quish", fonts_.title, pal_.ink);
    para("VERSION " QUISH_VERSION, fonts_.label, pal_.brass);
    para("Quish reads a QR code the way your phone would, and shows where it really goes before "
         "your phone goes there.",
         fonts_.body, pal_.ink);
    para("By itself it reads the code, never the website: it opens nothing and sends nothing. So the "
         "best grade is A, never A+, and the word safe does not appear.",
         fonts_.small, pal_.ink2);
    para("ONLINE CHECK", fonts_.label, pal_.brass);
    para("Only when you press O on a link and then Enter, Quish follows it from here: every redirect, "
         "the page it ends on, its certificate, and how old the domain is (from rdap.org). It runs no "
         "scripts and types nothing in. Whoever runs the link may see it was opened. Online findings "
         "can only lower a grade, because a page can look harmless to one visitor and not to the next.",
         fonts_.small, pal_.ink2);
    para("A grade is evidence, not a verdict. An ordinary-looking code can still lead to a page "
         "that asks for your card, and a strange one can be honest.",
         fonts_.small, pal_.ink2);
    para("CAMERA", fonts_.label, pal_.brass);
    para("O on the scan screen turns the picture: upright, turned, mirrored, mirrored and turned. "
         "The choice is kept.",
         fonts_.small, pal_.ink2);
    para("COLOPHON", fonts_.label, pal_.brass);
    para("Set in Source Serif 4, Inter and JetBrains Mono. Gold marks what to read; it never means "
         "good. Verdigris, the green that brass turns with age, marks a code with fewer findings, "
         "not a safe one. The rail under each grade shows where the score sits and, when a "
         "ceiling held it, where it would have been. The grading engine is forked from Gatekeeper "
         "for Flipper Zero; QR decoding is quirc by Daniel Beer.",
         fonts_.small, pal_.ink2);

    hint(root, {{"F", "up"}, {"X", "down"}, {"L", "theme"}, {"Esc", "back"}});
}

/* ---------------------------------------------------------- online check */

bool QuishUi::can_check_online() const {
    if (count_ == 0) return false;
    const QsPayload& p = payload();
    if (!p.has_url) return false;
    GkUrl u;
    return gk_url_parse(p.url, 0, &u) && gk_scheme_is_web(u.scheme);
}

void QuishUi::start_online() {
    web_done_ = false;
    web_stage_.clear();
    probe_.start(payload().url);
    go(Page::Online);
}

void QuishUi::poll_online() {
    if (page_ != Page::Online || web_done_) return;
    if (probe_.take(web_facts_)) {
        qs_web_grade(&result(), &web_facts_, &web_);
        web_done_ = true;
        stamp_pending_ = true;
        static const char* const outcomes[] = {"ok", "no network", "no answer", "certificate failed",
                                               "too many redirects", "not a web link"};
        const int o = static_cast<int>(web_facts_.outcome);
        LOG_INFO("online: {}, {} hop(s), ends at {}, {}{}{}; {} {} -> {} {}",
                 outcomes[o >= 0 && o < 6 ? o : 0], web_facts_.hop_count, web_.headline,
                 web_facts_.error[0] ? "error: " : "", web_facts_.error, web_facts_.domain_year ? "" : ", no domain date",
                 gk_grade_name(result().v.grade), result().v.score, gk_grade_name(web_.grade), web_.score);
        rebuild();
        return;
    }
    const std::string s = probe_.stage();
    if (!s.empty() && s != web_stage_ && status_) {
        web_stage_ = s;
        lv_label_set_text(status_, s.c_str());
    }
}

/* The online result in the shape the seal draws: the rail's ghost mark sits
 * at the offline score, so the drop shows as the span between them. */
QsResult QuishUi::online_as_result() const {
    QsResult r = result();
    r.v.raw_score = result().v.score;
    r.v.score = web_.score;
    r.v.grade = web_.grade;
    r.verdict_word = web_.word;
    r.action = web_.action;
    std::snprintf(r.headline, sizeof(r.headline), "%s", web_.headline);
    return r;
}

void QuishUi::build_ask(lv_obj_t* root) {
    title(root, "Check it online?", pal_.ink);

    lv_obj_t* card = box(root, 6, 34, kScreenWidth - 12, kScreenHeight - kHintHeight - 38, pal_.card);
    lv_obj_set_style_radius(card, 8, 0);
    lv_obj_set_style_pad_hor(card, 10, 0);
    lv_obj_set_style_pad_ver(card, 7, 0);
    lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(card, 5, 0);
    no_scroll(card);

    lv_obj_t* what = label(card, fonts_.body, pal_.ink,
                           "Quish opens the link from here and follows it to where it ends. It reads that page "
                           "without running it or typing anything in.");
    lv_obj_set_width(what, LV_PCT(100));
    lv_label_set_long_mode(what, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_t* cost = label(card, fonts_.small, pal_.ink2,
                           "Whoever runs the link may see it was opened. The domain is looked up at rdap.org.");
    lv_obj_set_width(cost, LV_PCT(100));
    lv_label_set_long_mode(cost, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_t* u = label(card, fonts_.code, pal_.brass, payload().url);
    lv_obj_set_width(u, LV_PCT(100));
    lv_label_set_long_mode(u, LV_LABEL_LONG_MODE_DOTS);

    hint(root, {{"Enter", "open it"}, {"Esc", "cancel"}});
}

void QuishUi::build_online(lv_obj_t* root) {
    if (!web_done_) {
        /* running: what it is doing, and a quiet bar that sweeps */
        title(root, "Checking online", pal_.ink);
        lv_obj_t* card = box(root, 6, 34, kScreenWidth - 12, kScreenHeight - kHintHeight - 38, pal_.card);
        lv_obj_set_style_radius(card, 8, 0);
        web_stage_ = probe_.stage();
        if (web_stage_.empty()) web_stage_ = "Following the link";
        status_ = label(card, fonts_.action, pal_.ink, web_stage_.c_str());
        lv_obj_set_pos(status_, 12, 12);
        lv_obj_t* u = label(card, fonts_.code, pal_.ink2, payload().url);
        lv_obj_set_width(u, kScreenWidth - 36);
        lv_label_set_long_mode(u, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_pos(u, 12, 34);
        constexpr int kTrackW = 120;
        lv_obj_t* track = box(card, 12, 64, kTrackW, 3, pal_.rule);
        lv_obj_set_style_radius(track, 2, 0);
        lv_obj_t* bead = box(track, 0, 0, 28, 3, pal_.shine);
        lv_obj_set_style_radius(bead, 2, 0);
        lv_anim_t a;
        lv_anim_init(&a);
        lv_anim_set_var(&a, bead);
        lv_anim_set_values(&a, 0, kTrackW - 28);
        lv_anim_set_duration(&a, 900);
        lv_anim_set_playback_duration(&a, 900);
        lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
        lv_anim_set_path_cb(&a, lv_anim_path_ease_in_out);
        lv_anim_set_exec_cb(&a, [](void* o, int32_t v) { lv_obj_set_x(static_cast<lv_obj_t*>(o), v); });
        lv_anim_start(&a);
        lv_obj_t* n = label(card, fonts_.small, pal_.ink3, "Nothing is typed in or sent from the page.");
        lv_obj_set_pos(n, 12, 78);
        hint(root, {{"Esc", "stop"}});
        return;
    }

    if (!web_.reached && web_facts_.outcome != QsWebTlsFailed && web_facts_.outcome != QsWebTooManyHops) {
        /* nothing to grade: say why, plainly */
        const QsWebFinding& f = web_.find[0];
        title(root, f.label, pal_.ink);
        lv_obj_t* card = box(root, 6, 34, kScreenWidth - 12, kScreenHeight - kHintHeight - 38, pal_.card);
        lv_obj_set_style_radius(card, 8, 0);
        lv_obj_set_style_pad_all(card, 10, 0);
        lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_style_pad_row(card, 6, 0);
        lv_obj_t* d = label(card, fonts_.body, pal_.ink, f.detail);
        lv_obj_set_width(d, LV_PCT(100));
        lv_label_set_long_mode(d, LV_LABEL_LONG_MODE_WRAP);
        if (web_.find_count > 1) {
            lv_obj_t* w = label(card, fonts_.small, pal_.ink2, web_.find[1].detail);
            lv_obj_set_width(w, LV_PCT(100));
            lv_label_set_long_mode(w, LV_LABEL_LONG_MODE_WRAP);
        }
        lv_obj_t* k = label(card, fonts_.small, pal_.ink2, "The grade from the code itself still stands.");
        lv_obj_set_width(k, LV_PCT(100));
        lv_label_set_long_mode(k, LV_LABEL_LONG_MODE_WRAP);
        hint(root, {{"Enter", "try again"}, {"Esc", "back"}});
        return;
    }

    const QsResult wr = online_as_result();
    char foot[32];
    if (wr.v.score < wr.v.raw_score) {
        std::snprintf(foot, sizeof(foot), "was %s %u", gk_grade_name(result().v.grade), result().v.score);
    } else {
        std::snprintf(foot, sizeof(foot), "%u, unchanged", wr.v.score);
    }
    seal(root, wr, foot);

    lv_obj_t* l = label(root, fonts_.label, pal_.brass, "ONLINE  IT ENDS AT");
    lv_obj_set_style_text_letter_space(l, 1, 0);
    lv_obj_set_pos(l, kRightX, 6);
    domain_box(root, web_.headline, 20);

    /* one line of route and age, the two facts people ask first */
    const int redirects = web_facts_.hop_count > 0 ? web_facts_.hop_count - 1 : 0;
    char sub[96];
    char age[40] = "";
    if (web_facts_.domain_age_days >= 0 && web_facts_.domain_age_days < 365) {
        std::snprintf(age, sizeof(age), "  domain %d days old", web_facts_.domain_age_days);
    } else if (web_facts_.domain_year > 0) {
        std::snprintf(age, sizeof(age), "  since %d", web_facts_.domain_year);
    }
    if (redirects == 0) std::snprintf(sub, sizeof(sub), "no redirects%s", age);
    else std::snprintf(sub, sizeof(sub), "%d redirect%s%s", redirects, redirects == 1 ? "" : "s", age);
    lv_obj_t* s = label(root, fonts_.code, pal_.ink2, sub);
    lv_obj_set_width(s, kRightW);
    lv_label_set_long_mode(s, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_pos(s, kRightX, 50);

    lv_obj_t* act = label(root, fonts_.action, pal_.ink, wr.action);
    lv_obj_set_width(act, kRightW);
    lv_label_set_long_mode(act, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_pos(act, kRightX, 68);

    int counted = 0;
    for (uint8_t i = 0; i < web_.find_count; i++) counted += web_.find[i].points > 0;
    char more[48];
    if (counted) std::snprintf(more, sizeof(more), "%d thing%s counted against it", counted, counted == 1 ? "" : "s");
    else std::snprintf(more, sizeof(more), "Nothing online counted against it");
    lv_obj_t* m = label(root, fonts_.small, counted ? grade_color(web_.grade) : pal_.ink3, more);
    lv_obj_set_pos(m, kRightX, 101);

    stub(root, 120, kScreenHeight - kHintHeight - 122);
    lv_obj_t* fu = label(root, fonts_.code, pal_.ink2, qs_web_final_url(&web_facts_));
    lv_obj_set_size(fu, kScreenWidth - 28, lv_font_get_line_height(fonts_.code));
    lv_label_set_long_mode(fu, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_pos(fu, 14, 129);

    hint(root, {{"Enter", "findings"}, {"Esc", "back"}});
}

void QuishUi::build_found(lv_obj_t* root) {
    title(root, "Found online", pal_.ink);

    scroll_ = lv_obj_create(root);
    lv_obj_remove_style_all(scroll_);
    lv_obj_set_pos(scroll_, 6, 34);
    lv_obj_set_size(scroll_, kScreenWidth - 12, kScreenHeight - kHintHeight - 36);
    lv_obj_set_style_bg_color(scroll_, pal_.card, 0);
    lv_obj_set_style_bg_opa(scroll_, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(scroll_, 8, 0);
    lv_obj_set_style_pad_hor(scroll_, 10, 0);
    lv_obj_set_style_pad_ver(scroll_, 6, 0);
    lv_obj_set_flex_flow(scroll_, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(scroll_, 2, 0);
    lv_obj_set_scrollbar_mode(scroll_, LV_SCROLLBAR_MODE_OFF);

    auto heading = [&](const char* text) {
        lv_obj_t* h = label(scroll_, fonts_.label, pal_.brass, text);
        lv_obj_set_style_text_letter_space(h, 1, 0);
        lv_obj_set_style_pad_top(h, 3, 0);
    };
    auto row = [&](int n, const char* left, lv_color_t lc, const char* right, lv_color_t rc, const char* under) {
        lv_obj_t* r = lv_obj_create(scroll_);
        lv_obj_remove_style_all(r);
        lv_obj_set_size(r, LV_PCT(100), LV_SIZE_CONTENT);
        no_scroll(r);
        char num[8];
        std::snprintf(num, sizeof(num), "%d", n);
        lv_obj_t* nl = label(r, fonts_.code, pal_.ink3, num);
        lv_obj_set_pos(nl, 0, 1);
        lv_obj_t* a = label(r, fonts_.body, lc, left);
        lv_obj_set_pos(a, 16, 0);
        lv_obj_set_size(a, kScreenWidth - 98, lv_font_get_line_height(fonts_.body));
        lv_label_set_long_mode(a, LV_LABEL_LONG_MODE_DOTS);
        if (right && right[0]) {
            lv_obj_t* b = label(r, fonts_.code, rc, right);
            lv_obj_align(b, LV_ALIGN_TOP_RIGHT, 0, 1);
        }
        if (under && under[0]) {
            lv_obj_t* u = label(scroll_, fonts_.small, pal_.ink2, under);
            lv_obj_set_width(u, LV_PCT(100));
            lv_obj_set_style_pad_left(u, 16, 0);
            lv_label_set_long_mode(u, LV_LABEL_LONG_MODE_WRAP);
        }
    };

    heading("THE ROUTE");
    for (uint8_t i = 0; i < web_facts_.hop_count; i++) {
        const QsWebHop& h = web_facts_.hop[i];
        char status[8] = "";
        if (h.status) std::snprintf(status, sizeof(status), "%d", h.status);
        lv_obj_t* r = lv_obj_create(scroll_);
        lv_obj_remove_style_all(r);
        lv_obj_set_size(r, LV_PCT(100), LV_SIZE_CONTENT);
        no_scroll(r);
        lv_obj_t* u = label(r, fonts_.code, i + 1 == web_facts_.hop_count ? pal_.ink : pal_.ink2, h.url);
        lv_obj_set_size(u, kScreenWidth - 66, lv_font_get_line_height(fonts_.code)); /* one line, dots */
        lv_label_set_long_mode(u, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_t* s = label(r, fonts_.code, pal_.ink3, status);
        lv_obj_align(s, LV_ALIGN_TOP_RIGHT, 0, 0);
    }

    heading("WHAT IT FOUND");
    for (uint8_t i = 0; i < web_.find_count; i++) {
        const QsWebFinding& f = web_.find[i];
        char pts[12];
        if (f.points) std::snprintf(pts, sizeof(pts), "-%u", f.points);
        else std::snprintf(pts, sizeof(pts), "note");
        row(i + 1, f.label, f.points ? pal_.ink : pal_.ink2, pts, f.points ? grade_color(web_.grade) : pal_.ink3, f.detail);
    }

    lv_obj_t* c = label(scroll_, fonts_.small, pal_.ink3,
                        "Online findings can only lower a grade. A page can look harmless to one visitor and not "
                        "to the next, and Quish never runs its scripts.");
    lv_obj_set_width(c, LV_PCT(100));
    lv_label_set_long_mode(c, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_style_pad_top(c, 4, 0);

    hint(root, {{"F", "up"}, {"X", "down"}, {"Esc", "back"}});
}

/* ------------------------------------------------------------------ shots */

void QuishUi::run_shot_script(const std::filesystem::path& dir) {
    shot_dir_ = dir;
    shot_index_ = 0;
    if (const char* th = std::getenv("QUISH_SHOT_THEME")) shot_theme_ = std::atoi(th) % theme_count();
    shot_timer_ = lv_timer_create(shot_timer_cb, 400, this);
}

void QuishUi::shot_timer_cb(lv_timer_t* t) {
    static_cast<QuishUi*>(lv_timer_get_user_data(t))->shot_step();
}

void QuishUi::shot_step() {
    /* Each step either acts or captures what the previous action built; the
     * 400 ms gap lets the deferred rebuild land and render first. */
    auto shot = [&](const char* name) {
        const auto r = platform::screenshot::capture_active_screen_to(shot_dir_ / (std::string(name) + ".png"));
        LOG_INFO("shot {}: {}", name, r.success ? r.path : r.error);
    };
    auto demo = [&](const char* name) {
        for (size_t i = 0; i < demo_count(); i++) {
            if (std::strcmp(demo_at(i).name, name) == 0) run_demo(i);
        }
    };
    switch (shot_index_++) {
        case 0: theme_ = shot_theme_; go(Page::Scan); break;
        case 1: shot("01-scan"); demo("sticker over a meter"); break;
        case 2: shot("02-sticker-over-meter"); why_sel_ = 0; go(Page::Why); break;
        case 3: shot("03-why"); go(Page::Detail); break;
        case 4: shot("04-detail"); demo("parcel card"); break;
        case 5: shot("05-parcel"); demo("UPI parking sign"); break;
        case 6: shot("06-upi-parking"); demo("cafe Wi-Fi"); break;
        case 7: shot("07-cafe-wifi"); demo("cafe menu"); break;
        case 8: shot("08-cafe-menu"); demo("dynamic QR poster"); break;
        case 9: shot("09-dynamic-qr"); go(Page::About); break;
        case 10: shot("10-about"); theme_ = shot_theme_ + 1; demo("parcel card"); break;
        case 11: shot("11-parcel-dark"); demo("UPI at a till"); break;
        case 12: shot("12-upi-till-dark"); go(Page::Scan); break;
        case 13: shot("13-scan-dark"); typed_ = "https://paypa1.com.account-verify.top/login"; go(Page::Type); break;
        case 14: shot("14-type-dark"); load_typed(); break;
        case 15: shot("15-typed-dark"); theme_ = shot_theme_; demo("dynamic QR poster"); break;
        case 16: go(Page::Ask); break;
        case 17: shot("16-online-ask"); web_done_ = false; page_ = Page::Online; rebuild(); break;
        case 18: {
            shot("17-online-running");
            /* a fixed sample, the local test server's phishing chain, so the
             * shots need no network */
            qs_web_facts_init(&web_facts_);
            web_facts_.outcome = QsWebOk;
            const char* hops[] = {"https://qrco.de/bfK2xA", "https://qrco.de/r/bfK2xA",
                                  "https://secure-parking-pay.top/landing", "https://secure-parking-pay.top/signin"};
            const int codes[] = {302, 301, 200, 200};
            for (int i = 0; i < 4; i++) {
                std::snprintf(web_facts_.hop[i].url, sizeof(web_facts_.hop[i].url), "%s", hops[i]);
                web_facts_.hop[i].status = codes[i];
            }
            web_facts_.hop_count = 4;
            web_facts_.via_meta_refresh = true;
            web_facts_.html = true;
            std::snprintf(web_facts_.title, sizeof(web_facts_.title), "PayPal: Log in to your account");
            web_facts_.asks_password = true;
            web_facts_.tls = true;
            std::snprintf(web_facts_.cert_issuer, sizeof(web_facts_.cert_issuer), "Let's Encrypt");
            web_facts_.cert_age_days = 1;
            web_facts_.domain_age_days = 4;
            web_facts_.domain_year = 2026;
            qs_web_grade(&result(), &web_facts_, &web_);
            web_done_ = true;
            go(Page::Online);
            break;
        }
        case 19: shot("18-online-result"); go(Page::Found); break;
        case 20: shot("19-online-found"); lv_obj_scroll_by_bounded(scroll_, 0, -96, LV_ANIM_OFF); break;
        case 21: shot("20-online-found-more"); go(Page::Scan); break;
        case 22: camera_error_.clear(); rebuild(); break; /* the sight, as if a camera were live */
        case 23: shot("21-sight"); break;
        default:
            lv_timer_delete(shot_timer_);
            shot_timer_ = nullptr;
            quit_ = true;
            break;
    }
}

} // namespace view
