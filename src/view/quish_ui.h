/*
 * Quish's screens and the keys that move between them.
 *
 *   Scan    -- live camera, waiting for a code
 *   Verdict -- grade, where it goes, what to do
 *   Why     -- ceilings and findings, worst first
 *   Detail  -- one finding: what, why, what to do
 *   Raw     -- exactly what the code says
 *   Type    -- check a link typed by hand
 *   About   -- what Quish can and cannot see, and the colophon
 *   Ask     -- before the online check: what it will do, and its cost
 *   Online  -- the check running, then its grade
 *   Found   -- the route it took and everything found online
 *
 * Every screen is rebuilt from scratch on entry: at 320x170 that is cheaper
 * than keeping state in widgets, and it means a theme change can never leave
 * a stale colour behind. Rebuilds are deferred with lv_async_call, so a key
 * handler never deletes the objects whose event it is running inside.
 *
 * SPDX-License-Identifier: MIT
 */
#pragma once

#include "camera_source.h"
#include "link_probe.h"
#include "qs_code.h"
#include "theme.h"

#include <cstdint>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace app {
class AssetManager;
}

namespace view {

enum class Page { Scan, Verdict, Why, Detail, Raw, Type, About, Ask, Online, Found };

class QuishUi {
public:
    QuishUi(app::AssetManager& assets, platform::CameraSource& camera, int theme, int camera_orientation);
    ~QuishUi();
    QuishUi(const QuishUi&) = delete;
    QuishUi& operator=(const QuishUi&) = delete;

    void start();
    bool quit_requested() const { return quit_; }
    int theme() const { return theme_; }
    int camera_orientation() const { return orientation_; }

    /** Make the store screenshots into `dir`, then ask to quit. */
    void run_shot_script(const std::filesystem::path& dir);

private:
    /* navigation */
    void go(Page page);
    void rebuild();
    static void rebuild_async(void* self);
    bool on_key(uint32_t key, bool long_pressed);
    static bool key_listener(uint32_t key, const char* name, bool long_pressed, void* user);

    /* results */
    void load_scan(const QsScan& scan, uint8_t codes_in_view, const char* demo_name);
    void load_typed();
    void run_demo(size_t index);
    const QsPayload& payload() const { return payloads_[current_]; }
    const QsResult& result() const { return results_[current_]; }

    /* screens */
    void build_scan(lv_obj_t* root);
    void build_verdict(lv_obj_t* root);
    void build_why(lv_obj_t* root);
    void build_detail(lv_obj_t* root);
    void build_raw(lv_obj_t* root);
    void build_type(lv_obj_t* root);
    void build_about(lv_obj_t* root);
    void build_ask(lv_obj_t* root);
    void build_online(lv_obj_t* root);
    void build_found(lv_obj_t* root);
    /* the online check */
    bool can_check_online() const;
    void start_online();
    void poll_online();
    QsResult online_as_result() const;

    /* pieces */
    lv_obj_t* label(lv_obj_t* parent, const lv_font_t* font, lv_color_t color, const char* text);
    using Keys = std::vector<std::pair<std::string, std::string>>; /* key cap, what it does */
    void hint(lv_obj_t* root, const Keys& keys, bool glass = false);
    lv_obj_t* box(lv_obj_t* parent, int x, int y, int w, int h, lv_color_t color, lv_opa_t opa = LV_OPA_COVER);
    void seal(lv_obj_t* root, const QsResult& r, const char* foot);
    lv_obj_t* hallmark(lv_obj_t* parent, int x, int y, int w, int h, lv_color_t fill, lv_color_t line);
    void stub(lv_obj_t* root, int y, int h);
    lv_obj_t* title(lv_obj_t* root, const char* text, lv_color_t color);
    void domain_box(lv_obj_t* root, const char* text, int y);
    void score_rail(lv_obj_t* parent, int x, int y, int w, const QsResult& r, bool letters);
    lv_color_t grade_tint(GkGrade g) const;
    void toast(const std::string& text);
    lv_color_t grade_color(GkGrade g) const;

    /* live camera */
    static void camera_timer_cb(lv_timer_t* t);
    void poll_camera();
    void paint_preview(const std::vector<uint32_t>& rgb);
    void set_text_if(lv_obj_t* l, std::string& shown, const std::string& text);
    void end_warm_up();
    void turn_camera();

    /* shots */
    static void shot_timer_cb(lv_timer_t* t);
    void shot_step();

    app::AssetManager& assets_;
    platform::CameraSource& camera_;
    Fonts fonts_;
    Palette pal_;
    int theme_{0};
    int orientation_{1};
    bool quit_{false};

    Page page_{Page::Scan};
    Page back_from_raw_{Page::Verdict};
    bool rebuild_pending_{false};
    lv_obj_t* screen_{nullptr};

    QsPayload payloads_[QS_SCAN_MAX]{};
    QsResult results_[QS_SCAN_MAX]{};
    uint8_t count_{0};
    uint8_t current_{0};
    uint8_t codes_in_view_{0};
    std::string demo_name_;
    size_t next_demo_{0};
    int why_sel_{0};
    int why_rows_{0};
    bool show_password_{false};
    std::string typed_;

    /* scan screen widgets, valid only while page_ == Scan */
    lv_obj_t* canvas_{nullptr};
    lv_obj_t* status_{nullptr};
    lv_obj_t* fps_{nullptr};
    std::vector<uint32_t> canvas_buf_;
    std::vector<uint32_t> preview_tmp_;
    uint32_t last_frame_{0};
    uint32_t last_seq_{0};
    /* the online check: runs only after the Ask screen says yes */
    platform::LinkProbe probe_;
    QsWebFacts web_facts_{};
    QsWebResult web_{};
    bool web_done_{false};
    std::string web_stage_;
    /* the hallmark's pixels, and whether the next one is struck with the stamp */
    std::vector<uint32_t> hallmark_buf_;
    bool stamp_pending_{false};
    /* camera numbers for the log: the first frame once per start, the rate every 10 s */
    int logged_first_ms_{-1};
    uint32_t fps_log_tick_{0};
    /* the sight's gold strokes, which breathe while the camera wakes */
    std::vector<lv_obj_t*> sight_;
    lv_obj_t* warm_{nullptr};
    std::string shown_status_;
    std::string shown_fps_;
    /* when the scan screen was left (the camera stops after a minute away) */
    uint32_t left_scan_tick_{0};
    /* the codes last shown, and when scanning resumed: the same codes are
     * not read again for a moment, or Esc would bounce straight back */
    std::string last_codes_;
    uint32_t resumed_tick_{0};
    std::string camera_error_;
    lv_timer_t* camera_timer_{nullptr};

    lv_obj_t* scroll_{nullptr}; /* scrollable body on Detail / Raw / About */
    lv_obj_t* toast_{nullptr};
    lv_timer_t* toast_timer_{nullptr};

    std::filesystem::path shot_dir_;
    int shot_index_{-1};
    int shot_theme_{0}; /* QUISH_SHOT_THEME: which theme the light half of the shots uses */
    lv_timer_t* shot_timer_{nullptr};
};

} // namespace view
