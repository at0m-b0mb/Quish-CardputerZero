/*
 * SPDX-License-Identifier: MIT
 */
#include "theme.h"

#include "asset_manager.h"

namespace view {

namespace {
const lv_font_t* or_default(const lv_font_t* f, const lv_font_t* fallback) {
    return f ? f : fallback;
}
} // namespace

Fonts load_fonts(app::AssetManager& assets) {
    Fonts f;
    f.grade = or_default(assets.load_font("SourceSerif4-Semibold.ttf", 64), &lv_font_montserrat_18);
    f.title = or_default(assets.load_font("SourceSerif4-Semibold.ttf", 20), &lv_font_montserrat_18);
    f.brand = or_default(assets.load_font("SourceSerif4-Semibold.ttf", 16), &lv_font_montserrat_16);
    f.action = or_default(assets.load_font("Inter-SemiBold.ttf", 13), &lv_font_montserrat_14);
    f.body = or_default(assets.load_font("Inter-Regular.ttf", 12), &lv_font_montserrat_12);
    f.small = or_default(assets.load_font("Inter-Regular.ttf", 11), &lv_font_montserrat_12);
    f.label = or_default(assets.load_font("Inter-SemiBold.ttf", 10), &lv_font_montserrat_10);
    f.domain = or_default(assets.load_font("JetBrainsMono-Regular.ttf", 17), &lv_font_montserrat_16);
    f.domain_small = or_default(assets.load_font("JetBrainsMono-Regular.ttf", 13), &lv_font_montserrat_12);
    f.code = or_default(assets.load_font("JetBrainsMono-Regular.ttf", 11), &lv_font_montserrat_12);
    return f;
}

namespace {
const QsTheme& theme_at(int i) {
    const int n = QS_THEME_COUNT;
    return QS_THEMES[((i % n) + n) % n];
}
} // namespace

int theme_count() {
    return QS_THEME_COUNT;
}

const char* theme_name(int theme) {
    return theme_at(theme).name;
}

Palette palette(int theme) {
    const QsTheme& t = theme_at(theme);
    Palette p;
    p.dark = t.dark != 0;
    p.paper = lv_color_hex(t.paper);
    p.card = lv_color_hex(t.card);
    p.rule = lv_color_hex(t.rule);
    p.ink = lv_color_hex(t.ink);
    p.ink2 = lv_color_hex(t.ink2);
    p.ink3 = lv_color_hex(t.ink3);
    p.brass = lv_color_hex(t.accent);
    p.shine = lv_color_hex(t.shine);
    p.grade_ok = lv_color_hex(t.ok);
    p.grade_warn = lv_color_hex(t.warn);
    p.grade_bad = lv_color_hex(t.bad);
    p.invert_bg = lv_color_hex(t.invert_bg);
    p.invert_fg = lv_color_hex(t.invert_fg);
    p.tint_ok = lv_color_hex(t.tint_ok);
    p.tint_warn = lv_color_hex(t.tint_warn);
    p.tint_bad = lv_color_hex(t.tint_bad);
    p.glass = lv_color_hex(t.glass);
    p.brass_hex = t.accent;
    p.ink_hex = t.ink;
    return p;
}

void apply_lvgl_theme(lv_display_t* display, int theme, const lv_font_t* font) {
    if (!display) {
        return;
    }
    const auto p = palette(theme);
    lv_theme_t* lt = lv_theme_default_init(display, p.brass, p.shine, p.dark, font);
    lv_display_set_theme(display, lt);
}

} // namespace view
