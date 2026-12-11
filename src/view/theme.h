/*
 * Quish theme: screen geometry, colour roles resolved for the current mode,
 * and the three typefaces.
 *
 *   serif (Source Serif 4 Semibold) -- identity and figures: the wordmark,
 *                                      the grade letter, screen titles
 *   sans  (Inter)                   -- controls, labels, sentences
 *   mono  (JetBrains Mono)          -- anything the code itself said
 *
 * SPDX-License-Identifier: MIT
 */
#pragma once

#include "lvgl.h"
#include "quish_tokens.h"

namespace app {
class AssetManager;
}

namespace view {

constexpr int kScreenWidth = 320;
constexpr int kScreenHeight = 170;
constexpr int kHintHeight = 20;

struct Fonts {
    const lv_font_t* grade{nullptr}; /* serif 64: the letter */
    const lv_font_t* title{nullptr}; /* serif 20: screen titles */
    const lv_font_t* brand{nullptr}; /* serif 16: the wordmark over the camera */
    const lv_font_t* action{nullptr}; /* sans semibold 13 */
    const lv_font_t* body{nullptr}; /* sans 12 */
    const lv_font_t* small{nullptr}; /* sans 11 */
    const lv_font_t* label{nullptr}; /* sans semibold 10: small caps labels */
    const lv_font_t* domain{nullptr}; /* mono 17: the inverted domain */
    const lv_font_t* domain_small{nullptr}; /* mono 13: a domain too long for 17 */
    const lv_font_t* code{nullptr}; /* mono 11: raw text, URL anatomy */
};

/** Load the bundled faces; anything that fails falls back to Montserrat so a
 *  missing file costs looks, not the app. */
Fonts load_fonts(app::AssetManager& assets);

struct Palette {
    bool dark{false};
    lv_color_t paper, card, rule, ink, ink2, ink3, brass, shine;
    lv_color_t grade_ok, grade_warn, grade_bad, invert_bg, invert_fg;
    lv_color_t tint_ok, tint_warn, tint_bad, glass;
    uint32_t brass_hex{0}; /* for LVGL recolor markup in hint lines */
    uint32_t ink_hex{0};
};

/** The palette of QS_THEMES[theme] (wrapped into range). */
Palette palette(int theme);
const char* theme_name(int theme);
int theme_count();
void apply_lvgl_theme(lv_display_t* display, int theme, const lv_font_t* font);

} // namespace view
