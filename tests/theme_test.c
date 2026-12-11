/* Every text colour Quish draws, against every ground it is drawn on, in both
 * themes. Contrast is a floor, not the goal -- but a floor checked by a test
 * catches what the eye passes on a laptop and fails on a 1.9" panel outdoors.
 */
#include "../src/view/quish_tokens.h"

#include <math.h>
#include <stdio.h>

static unsigned checks, fails;

static double lin(double c) {
    c /= 255.0;
    return c <= 0.03928 ? c / 12.92 : pow((c + 0.055) / 1.055, 2.4);
}

static double lum(uint32_t rgb) {
    return 0.2126 * lin((rgb >> 16) & 0xFF) + 0.7152 * lin((rgb >> 8) & 0xFF) + 0.0722 * lin(rgb & 0xFF);
}

static double ratio(uint32_t a, uint32_t b) {
    double la = lum(a), lb = lum(b);
    if(la < lb) {
        double t = la;
        la = lb;
        lb = t;
    }
    return (la + 0.05) / (lb + 0.05);
}

static void need(const QsTheme* th, const char* what, uint32_t fg, uint32_t bg, double min) {
    double r = ratio(fg, bg);
    checks++;
    if(r < min) {
        fails++;
        printf("  FAIL %-10s %-26s %.2f < %.1f\n", th->name, what, r, min);
    }
}

int main(void) {
    for(int i = 0; i < QS_THEME_COUNT; i++) {
        const QsTheme* t = &QS_THEMES[i];
        /* body text: AA 4.5; the panel is small and often outdoors, so ink
         * is held to AAA 7 */
        need(t, "ink on paper", t->ink, t->paper, 7.0);
        need(t, "ink on card", t->ink, t->card, 7.0);
        need(t, "ink2 on paper", t->ink2, t->paper, 4.5);
        need(t, "ink2 on card", t->ink2, t->card, 4.5);
        need(t, "ink3 hint on paper", t->ink3, t->paper, 4.5);
        need(t, "ink3 hint on card", t->ink3, t->card, 4.5);
        need(t, "accent on paper", t->accent, t->paper, 4.5);
        need(t, "accent on card", t->accent, t->card, 4.5);
        need(t, "grade ok on paper", t->ok, t->paper, 4.5);
        need(t, "grade warn on paper", t->warn, t->paper, 4.5);
        need(t, "grade bad on paper", t->bad, t->paper, 4.5);
        need(t, "grade ok on its tint", t->ok, t->tint_ok, 4.5);
        need(t, "grade warn on its tint", t->warn, t->tint_warn, 4.5);
        need(t, "grade bad on its tint", t->bad, t->tint_bad, 4.5);
        need(t, "ink on ok tint", t->ink, t->tint_ok, 7.0);
        need(t, "ink on warn tint", t->ink, t->tint_warn, 7.0);
        need(t, "ink on bad tint", t->ink, t->tint_bad, 7.0);
        need(t, "ink2 on ok tint", t->ink2, t->tint_ok, 4.5);
        need(t, "ink2 on warn tint", t->ink2, t->tint_warn, 4.5);
        need(t, "ink2 on bad tint", t->ink2, t->tint_bad, 4.5);
        need(t, "ink on glass", t->ink, t->glass, 7.0);
        need(t, "ink2 on glass", t->ink2, t->glass, 4.5);
        need(t, "inverted domain", t->invert_fg, t->invert_bg, 7.0);
        /* shine carries no words; it only has to be visible as a mark */
        need(t, "shine mark on paper", t->shine, t->paper, 2.0);
        /* hints must read as quieter than secondary text */
        checks++;
        if(!(ratio(t->ink3, t->paper) < ratio(t->ink2, t->paper))) {
            fails++;
            printf("  FAIL %-10s ink3 is not quieter than ink2\n", t->name);
        }
        /* the grade colours are told apart by hue, not brightness: keep
         * them apart in RGB. Brass and oxblood sit about 62 apart; colour is
         * never the only cue (the letter and the word always come with it),
         * so 55 is the floor that still catches two grades drifting together. */
        const uint32_t g[3] = {t->ok, t->warn, t->bad};
        for(int a = 0; a < 3; a++) {
            for(int b = a + 1; b < 3; b++) {
                double d = 0;
                for(int s = 0; s < 24; s += 8) {
                    double x = (double)((g[a] >> s) & 0xFF) - (double)((g[b] >> s) & 0xFF);
                    d += x * x;
                }
                checks++;
                if(sqrt(d) < 55.0) {
                    fails++;
                    printf("  FAIL %-10s grade colours %d and %d too alike (%.0f)\n", t->name, a, b, sqrt(d));
                }
            }
        }
        printf("  %-10s checked\n", t->name);
    }
    printf("\n%u checks, %u failures\n", checks, fails);
    return fails ? 1 : 0;
}
