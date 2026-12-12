/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef UI2_RIM_H
#define UI2_RIM_H
#include <stdlib.h>
#include <math.h>
#include "ui2.h"
/* the Now Playing cover with its rim darkened (full bleed, but the ring and the edge keep their contrast; the art itself is untouched inside r<.72).
 * Baked into a copy (the stock buffer is shared with the saver); a disc is rotation-symmetric, so the spin reads the same copy. Two buffers: the spin may still be reading the last one. */
static lv_image_dsc_t g_rimd[2]; static uint32_t *g_rimb[2]; static int g_rimi; static float g_rimlut[181];
static const lv_image_dsc_t *u2_rim_dark(const lv_image_dsc_t *s){
    if(!s || !s->data || s->header.w != 360 || s->header.h != 360 || (s->header.cf != LV_COLOR_FORMAT_ARGB8888 && s->header.cf != LV_COLOR_FORMAT_XRGB8888)) return s;
    int i = g_rimi ^ 1; if(!g_rimb[i]) g_rimb[i] = malloc(360 * 360 * 4); if(!g_rimb[i]) return s;
    if(!g_rimlut[180]){ for(int r = 0; r <= 180; r++){ float u = r / 180.f, t = (u - .72f) / .28f; if(t < 0) t = 0; if(t > 1) t = 1; g_rimlut[r] = 1.f - .46f * t * t * (3.f - 2.f * t); } g_rimlut[0] = 1.f; }
    const uint32_t *src = (const uint32_t *)s->data; int st = s->header.stride ? s->header.stride / 4 : 360; uint32_t *o = g_rimb[i];
    for(int y = 0; y < 360; y++) for(int x = 0; x < 360; x++){
        int dx = x - 180, dy = y - 180, r2 = dx * dx + dy * dy; uint32_t p = src[y * st + x];
        float fb = y > 223 ? 1.f - .35f * (y - 223) / 137.f : 1.f;   /* the lower part darkens too (the title sheet sits there) */
        if(r2 < 130 * 130 && fb >= 1.f){ o[y * 360 + x] = p; continue; }   /* inside r<.72 and above the sheet: untouched */
        int r = (int)(sqrtf((float)r2) + .5f); if(r > 180) r = 180; int f = (int)(g_rimlut[r] * fb * 256.f);
        o[y * 360 + x] = (p & 0xff000000u) | ((((p >> 16) & 255) * f >> 8) << 16) | ((((p >> 8) & 255) * f >> 8) << 8) | (((p & 255) * f) >> 8);
    }
    g_rimd[i] = *s; g_rimd[i].data = (const uint8_t *)o; g_rimd[i].header.stride = 360 * 4; g_rimd[i].header.cf = LV_COLOR_FORMAT_ARGB8888; g_rimi = i;
    return &g_rimd[i];
}

#endif
