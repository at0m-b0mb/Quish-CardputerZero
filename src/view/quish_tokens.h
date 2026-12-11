/* Quish themes.
 *
 * Every theme is a complete set of colour roles declared here and nowhere
 * else, so no screen can pick a colour of its own and no theme can forget a
 * role. tests/theme_test.c checks every text pairing in every theme against
 * WCAG AA; a theme does not ship until it passes. docs/UI.md explains the
 * roles and the rules.
 *
 *   accent -- deep enough to be small text on the ground: labels, keys
 *   shine  -- bright, used only on marks that carry no words (sight corners,
 *             the selection tick)
 *   ok / warn / bad -- the grade colours, each with a quiet tint for the seal.
 *             A and B are verdigris ("fewer findings", never "safe"), C is
 *             brass, D and F are oxblood. They mean exactly that and nothing
 *             else, in every theme.
 *   glass  -- the bars laid over the live camera picture, drawn at ~80%
 *
 * Dark themes never lean blue.
 *
 * Plain C so the contrast test can include it without LVGL.
 */
#pragma once

#include <stdint.h>

typedef struct {
    const char* name; /* shown to the user, and stored in quish.conf in lower case */
    int dark; /* which way LVGL's own widgets lean */
    uint32_t paper, card, rule;
    uint32_t ink, ink2, ink3;
    uint32_t accent, shine;
    uint32_t ok, warn, bad;
    uint32_t tint_ok, tint_warn, tint_bad;
    uint32_t glass;
    uint32_t invert_bg, invert_fg;
} QsTheme;

static const QsTheme QS_THEMES[] = {
    /* Paper: a good notebook. Warm white, white cards, brass and gold. */
    {"Paper", 0, 0xF3F1EC, 0xFFFFFF, 0xD9D3C7, 0x1C1A17, 0x55504A, 0x6B655C, 0x7A5A12, 0xC9A227, 0x245840,
     0x7A5A12, 0x9B2C2C, 0xE3EDE5, 0xF2E9D3, 0xF5E2DE, 0xF3F1EC, 0x1C1A17, 0xF3F1EC},
    /* Noir: true black, graphite cards, champagne gold. */
    {"Noir", 1, 0x000000, 0x141414, 0x2C2C2C, 0xF2EFE8, 0xC2BBB1, 0x9C968D, 0xD9B44A, 0xE2C25A, 0x8FD0AB,
     0xD9B44A, 0xF08A80, 0x0D1D15, 0x211907, 0x260E0C, 0x000000, 0xF2EFE8, 0x000000},
    /* Verdigris: an old instrument. Deep patina green, cream ink, polished brass. */
    {"Verdigris", 1, 0x0E241D, 0x163128, 0x2B4A3F, 0xF1EBDD, 0xCFC8B6, 0xA9A391, 0xDDB65C, 0xE8C76E, 0xA6E0BF,
     0xE2BE62, 0xF4A196, 0x173A2D, 0x2D2913, 0x3A1E1A, 0x0E241D, 0xF1EBDD, 0x0E241D},
    /* Rosewood: the playful one. Warm cream, rosewood ink, rose gold. */
    {"Rosewood", 0, 0xF7EFE9, 0xFFFCFA, 0xE7D5CB, 0x2B1718, 0x5C4345, 0x6D5456, 0x8A4536, 0xCF9580, 0x245840,
     0x7A5A12, 0x9B2C2C, 0xE2ECE2, 0xF3E7D0, 0xF6DFDC, 0xF7EFE9, 0x2B1718, 0xF7EFE9},
};

#define QS_THEME_COUNT ((int)(sizeof(QS_THEMES) / sizeof(QS_THEMES[0])))
#define QS_THEME_PAPER 0
#define QS_THEME_NOIR 1
