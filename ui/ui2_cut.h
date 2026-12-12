/* SPDX-License-Identifier: GPL-3.0-or-later */
/* ui2_cut: the CUTOUT rule for theme pictures. A picture is read per pixel:
 *   transparent  nothing        MAGENTA (255,0,255)  an area the code fills with a theme colour (a darker magenta darkens it: shading)        any other colour  shown exactly as drawn (white, grey, black included)
 * u2_cut_split turns one ARGB picture into up to three layers that stack to the original: fill (A8, tinted by the role colour), shade (A8, black) and lit (ARGB, the
 * colours as drawn). A layer the picture does not need is NULL. Pure pixel work: no theme state, no widgets (those live in ui2.c). */
#ifndef UI2_CUT_H
#define UI2_CUT_H
#include "lvgl/lvgl.h"
typedef struct { lv_draw_buf_t *fill, *shade, *lit; int w, h; } u2_cut_t;
int  u2_cut_split(const lv_image_dsc_t *src, u2_cut_t *o);   /* 0 ok; <0 not an ARGB8888 picture (use it as drawn) */
void u2_cut_free(u2_cut_t *o);
float u2_cut_key(int r, int g, int b, float *L);              /* 0 a literal colour .. 1 the fill key (magenta family); *L = brightness, the shading */
#endif
