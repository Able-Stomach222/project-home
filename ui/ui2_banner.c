/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 the project HOME authors */
/* A wide artist banner (banner.jpg / banner.png in the artist's folder), decoded once to the size it is shown at: scaled to cover the box, centred, cropped.
 * The three most recent are kept (a page that is leaving may still point at the one before). stb_image is public domain (third_party/stb-1ee679ca). */
#pragma GCC optimize ("wrapv", "no-strict-aliasing")
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wcast-qual"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#pragma GCC diagnostic ignored "-Wimplicit-fallthrough"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#include <stdio.h>
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#include "third_party/stb-1ee679ca/stb_image.h"
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "lvgl/lvgl.h"
#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "third_party/stb-1ee679ca/stb_image_write.h"
#include "ui2_banner.h"

#define NSLOT 3
static struct { char path[300]; int w, h; long mt, sz; uint8_t *px; lv_image_dsc_t d; } S_[NSLOT]; static int g_next;

const lv_image_dsc_t *u2_banner(const char *path, int w, int h){
    if(!path || !path[0] || w < 16 || h < 16 || w > 720 || h > 720) return NULL;
    struct stat st; if(stat(path, &st) != 0 || st.st_size < 500 || st.st_size > 8L * 1024 * 1024) return NULL;
    for(int i = 0; i < NSLOT; i++) if(S_[i].px && S_[i].w == w && S_[i].h == h && S_[i].mt == (long)st.st_mtime && S_[i].sz == (long)st.st_size && !strcmp(S_[i].path, path)) return &S_[i].d;
    int iw = 0, ih = 0, ic = 0; if(!stbi_info(path, &iw, &ih, &ic) || iw < 8 || ih < 8 || (long)iw * ih > 4L * 1000 * 1000) return NULL;   /* up to 4 MP: a bigger one would stall the screen */
    uint8_t *src = stbi_load(path, &iw, &ih, &ic, 3); if(!src) return NULL;
    uint8_t *out = malloc((size_t)w * h * 4); if(!out){ stbi_image_free(src); return NULL; }
    /* cover-fit: scale so the box is filled, then take the middle */
    float sc = (float)w / iw; if((float)h / ih > sc) sc = (float)h / ih;
    float ox = (iw * sc - w) / 2.f, oy = (ih * sc - h) / 2.f, inv = 1.f / sc;   /* one output pixel covers `inv` source pixels each way: averaged (a box) so a big image does not shimmer */
    int bx = (int)(inv + .5f); if(bx < 1) bx = 1; if(bx > 8) bx = 8;
    for(int y = 0; y < h; y++) for(int x = 0; x < w; x++){
        float sx = (x + ox + .5f) * inv - bx * .5f, sy = (y + oy + .5f) * inv - bx * .5f; int x0 = (int)sx, y0 = (int)sy; unsigned r = 0, g = 0, b = 0, n = 0;
        for(int j = 0; j < bx; j++) for(int i = 0; i < bx; i++){ int xx = x0 + i, yy = y0 + j; if(xx < 0) xx = 0; if(yy < 0) yy = 0; if(xx >= iw) xx = iw - 1; if(yy >= ih) yy = ih - 1; const uint8_t *p = src + ((size_t)yy * iw + xx) * 3; r += p[0]; g += p[1]; b += p[2]; n++; }
        uint8_t *o = out + ((size_t)y * w + x) * 4; o[0] = (uint8_t)(b / n); o[1] = (uint8_t)(g / n); o[2] = (uint8_t)(r / n); o[3] = 255;   /* XRGB8888, little-endian: B G R X */
    }
    stbi_image_free(src);
    int k = g_next; g_next = (g_next + 1) % NSLOT; free(S_[k].px);
    snprintf(S_[k].path, sizeof S_[k].path, "%s", path); S_[k].w = w; S_[k].h = h; S_[k].mt = (long)st.st_mtime; S_[k].sz = (long)st.st_size; S_[k].px = out;
    memset(&S_[k].d, 0, sizeof S_[k].d);
    S_[k].d.header.magic = LV_IMAGE_HEADER_MAGIC; S_[k].d.header.cf = LV_COLOR_FORMAT_XRGB8888; S_[k].d.header.w = (uint32_t)w; S_[k].d.header.h = (uint32_t)h; S_[k].d.header.stride = (uint32_t)w * 4;
    S_[k].d.data = out; S_[k].d.data_size = (uint32_t)w * h * 4;
    return &S_[k].d;
}

/* a picture of any shape -> a centred square crop (never squashed), n x n, saved as a JPEG: the Disc's own cover maker squeezes a wide photo into a square, so it is fed this instead. 0 = done */
int u2_crop_square_jpeg(const char *in, const char *out, int n){
    struct stat st; if(!in || !out || n < 32 || n > 1024 || stat(in, &st) != 0 || st.st_size < 500 || st.st_size > 8L * 1024 * 1024) return -1;
    int iw = 0, ih = 0, ic = 0; if(!stbi_info(in, &iw, &ih, &ic) || iw < 8 || ih < 8 || (long)iw * ih > 4L * 1000 * 1000) return -1;
    uint8_t *src = stbi_load(in, &iw, &ih, &ic, 3); if(!src) return -1;
    int side = iw < ih ? iw : ih, x0 = (iw - side) / 2, y0 = (ih - side) / 2;
    uint8_t *o = malloc((size_t)n * n * 3); if(!o){ stbi_image_free(src); return -1; }
    int bx = side / n; if(bx < 1) bx = 1; if(bx > 8) bx = 8;
    for(int y = 0; y < n; y++) for(int x = 0; x < n; x++){
        int sx = x0 + (int)((long)x * side / n), sy = y0 + (int)((long)y * side / n); unsigned r = 0, g = 0, b = 0, c = 0;
        for(int j = 0; j < bx; j++) for(int i = 0; i < bx; i++){ int xx = sx + i, yy = sy + j; if(xx >= iw) xx = iw - 1; if(yy >= ih) yy = ih - 1; const uint8_t *p = src + ((size_t)yy * iw + xx) * 3; r += p[0]; g += p[1]; b += p[2]; c++; }
        uint8_t *d = o + ((size_t)y * n + x) * 3; d[0] = (uint8_t)(r / c); d[1] = (uint8_t)(g / c); d[2] = (uint8_t)(b / c);
    }
    stbi_image_free(src);
    int ok = stbi_write_jpg(out, n, n, 3, o, 90); free(o);
    return ok ? 0 : -1;
}
