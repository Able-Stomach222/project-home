/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 the project HOME authors */
#pragma once
#include "lvgl/lvgl.h"
const lv_image_dsc_t *u2_icon(const char *name, int px);
/* theme pictures: one small container format, "U2IM": 12-byte header (magic U2IM, u16 w, u16 h, u8 fmt 0 = RGB565 / 1 = ARGB8888 / 2 = A8, 3 pad) then the pixels, tightly packed.
 * The player has no PNG decoder: the web builder / tools/u2im.py write this. Sprites, masks, nine-slices and tiles are all this one format. */
typedef struct { lv_image_dsc_t d; uint8_t *buf; int slice; int trim, ox, oy, bl; } u2_img_t;   /* trim: a sprite drawn past its box, stored cropped; (ox, oy) = its top-left against the box's top-left (negative = outside). bl: a nine-slice's overdraw margin, px */   /* slice: nine-slice corner size in px (header byte 9), 0 = none */
#define U2_LOAD_RETRY (-2)   /* u2_img_load: the read failed (card busy, memory), the file may be fine: try again later. -1 = no such file or not a valid picture */
int  u2_img_load(const char *path, u2_img_t *o);   /* 0 ok (o->d is ready to show); strict: a plain file, exact size, w/h 1..360, <= the file cap */
int  u2_img_load_bg(const char *path, u2_img_t *o);   /* the same, with the larger full-screen backdrop cap */
void u2_img_free(u2_img_t *o);
int  u2_img_ok(const u2_img_t *o);
/* a theme's full-colour picture for a slot: <icons dir>/<name>_<w>.u2i, exactly w px wide (a joined button: disc + glyph in one image). NULL = the theme has none (the built-in is drawn). Kept for the session. */
const u2_img_t *u2_sprite_img(const char *name, int w);   /* the same picture with its placement (ox, oy) */
const lv_image_dsc_t *u2_sprite(const char *name, int w);
/* a theme's nine-slice for a slot: <icons dir>/nine_<name>.u2i, any size, corners = its slice size. NULL = none. */
const u2_img_t *u2_nine(const char *name);
