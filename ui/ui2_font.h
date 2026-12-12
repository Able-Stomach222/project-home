/* SPDX-License-Identifier: GPL-3.0-or-later */
/* ui2_font: a theme's own letters. A theme may carry two glyph sheets (a small and a large one), each in two pages (ASCII 32..127, Latin-1 160..255), 12 columns x 8 rows of equal cells (small 16x20 px, large 28x32 px),
 * white ink as A8. The sheets are plain pictures (font_s_a.u2i, font_s_b.u2i, font_l_a.u2i, font_l_b.u2i); a font file is only ever used on the PC, baked to these at export, so the Disc
 * needs no font engine and no font is shipped in a theme (the pixels are).
 * One hook: ui2.c's FN() hands every face it picks to u2f_wrap(). With no theme font, or a size the sheets do not serve, the SAME pointer comes back, so the stock look is untouched.
 * With a sheet the face is a wrapper with the stock face's line height and baseline (layout cannot move) whose fallback is the stock face: a character the sheet lacks, or leaves blank,
 * is drawn by the stock font, and Japanese titles and symbols are the stock font as before.
 * Size rule (no scaling, ever: it would break pixel fonts): stock text of 12 px and under is stock; 13..20 px uses the small sheet; 21..40 px the large one; above that stock. */
#ifndef UI2_FONT_H
#define UI2_FONT_H
#include "lvgl/lvgl.h"
#include "ui2_themes.h"
#define U2F_SMALL_W 16      /* cell sizes, px */
#define U2F_SMALL_H 20
#define U2F_LARGE_W 28
#define U2F_LARGE_H 32
#define U2F_COLS 12         /* every page: 12 columns x 8 rows (96 cells) */
#define U2F_ROWS 8
void u2f_free(void);                                           /* drop the sheets (no theme font) */
void u2f_load(const char *dir, const u2_theme_t *t);           /* read <dir>/font_{s,l}_{a,b}.u2i; metrics from t->fbase/fgap/fspace; none found = no theme font */
int  u2f_active(void);                                         /* 1 when a theme font is loaded */
const lv_font_t *u2f_wrap(const lv_font_t *base, int px);
/* the same letters squeezed to pct percent of their width (90, 80 or 70), for a label that does not fit at full width. NULL if f is not one of the theme's fonts, or the font is crisp (a pixel font is never squeezed) */
const lv_font_t *u2f_squeeze(const lv_font_t *f, int pct);
int u2f_is(const lv_font_t *f);      /* base itself unless a sheet serves px */
#endif
