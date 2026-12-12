/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef UI2_BANNER_H
#define UI2_BANNER_H
#include "lvgl/lvgl.h"
/* the file decoded to exactly w x h pixels (cover-fit, centred); NULL when it can't be read. The image stays valid until three later banners have been loaded. */
const lv_image_dsc_t *u2_banner(const char *path, int w, int h);
int u2_crop_square_jpeg(const char *in, const char *out, int n);   /* centre-crop to a square n x n JPEG; 0 on success */
#endif
