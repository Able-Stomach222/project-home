/* SPDX-License-Identifier: GPL-3.0-or-later */
/* ui2_skin: how a theme's pictures become widgets. One place for the rules every themed slot follows:
 *   sprite / panel lookup by slot name, the cutout split (magenta = a role colour, anything else as drawn), overdraw past the box (bleed), role binding so the picture follows the live palette.
 * ui2.c asks for a slot by name and gets a widget, or NULL when the theme has none (then it draws the stock look). */
#ifndef UI2_SKIN_H
#define UI2_SKIN_H
#include "ui2_int.h"
#include "ui2_icons.h"
void skin_theme_changed(void);                                           /* the theme changed: forget the cached stretched panels */
void skin_ovf(lv_obj_t *a);   /* overflow visible AND an ext draw size, so what is drawn past the box really shows */
void skin_bleed_open(lv_obj_t *o);                                       /* let a picture drawn past its box show: the box and every non-scrolling ancestor stop clipping */
lv_obj_t *skin_box(lv_obj_t *box, const char *slot);                     /* a panel for the slot replaces the box's own fill; returns the picture or NULL */
lv_obj_t *skin_sprite(lv_obj_t *parent, const char *slot, int w, int x, int y);   /* a picture of width w for the slot at (x, y), cut by its role; NULL when the theme has none */
void skin_dot_dial(lv_obj_t *dot, int on, uint32_t col_on, uint32_t col_off); /* the Speed Dial page dots: dialdoton/dialdotoff, else the shared dots */
void skin_dot(lv_obj_t *dot, int on, uint32_t col_on, uint32_t col_off); /* a marker row's dot: the theme's picture for the state, else the fill colour */
void skin_tint(lv_obj_t *im, const lv_image_dsc_t *d, uint32_t rgb);     /* a picture with a magenta middle is shown in rgb */
int skin_haskey(const lv_image_dsc_t *d);                                /* a picture with any magenta pixel (to be tinted as a whole) */
lv_obj_t *skin_nine_attach(lv_obj_t *o, const u2_img_t *im);             /* a v1/v2 panel: the picture as drawn, stretched to the box */
lv_draw_buf_t *skin_nine_mask(lv_obj_t *box, const u2_img_t *im);        /* only the SHAPE of a panel, as an A8 mask the size of the box (NULL if the box has no size yet) */
void skin_place(lv_obj_t *im, const char *slot, int w, int x, int y, int num, int den, lv_obj_t *open);   /* position a (maybe trimmed) picture: (x,y) plus its stored offset scaled num/den; open = the box to let it overflow */
#endif
