/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "ui2_cut.h"
#include <math.h>
#include <string.h>
float u2_cut_key(int r, int g, int b, float *L){   /* how much of this colour is the FILL KEY (magenta family): 0 = a literal colour .. 1 = fill; *L = its brightness (shading) */
    int mx = r > b ? r : b, mn = r < b ? r : b; if(L) *L = mx / 255.f; if(mx < 8) return 0;
    float kc = (float)(mn - g) / mx, bal = (float)mn / mx, wk = (kc - .3f) / .5f, wb = (bal - .6f) / .3f;
    wk = wk < 0 ? 0 : wk > 1 ? 1 : wk; wb = wb < 0 ? 0 : wb > 1 ? 1 : wb; return wk * wb;
}
void u2_cut_free(u2_cut_t *o){ if(o->fill) lv_draw_buf_destroy(o->fill); if(o->shade) lv_draw_buf_destroy(o->shade); if(o->lit) lv_draw_buf_destroy(o->lit); memset(o, 0, sizeof *o); }
int u2_cut_split(const lv_image_dsc_t *src, u2_cut_t *o){
    memset(o, 0, sizeof *o);
    if(!src || !src->data || src->header.cf != LV_COLOR_FORMAT_ARGB8888) return -1;
    int w = src->header.w, h = src->header.h, st = src->header.stride; o->w = w; o->h = h;
    int nf = 0, ns = 0, nl = 0;   /* first pass: which layers carry anything */
    for(int y = 0; y < h; y++){ const uint8_t *r = (const uint8_t *)src->data + (size_t)y * st;
        for(int x = 0; x < w; x++){ int a = r[x * 4 + 3]; if(!a) continue; float L, wf = u2_cut_key(r[x * 4 + 2], r[x * 4 + 1], r[x * 4], &L);
            if(wf > 0) { nf++; if(L < .98f) ns++; } if(wf < 1) nl++; } }
    if(nf) o->fill = lv_draw_buf_create(w, h, LV_COLOR_FORMAT_A8, 0);
    if(ns) o->shade = lv_draw_buf_create(w, h, LV_COLOR_FORMAT_A8, 0);
    if(nl) o->lit = lv_draw_buf_create(w, h, LV_COLOR_FORMAT_ARGB8888, 0);
    if((nf && !o->fill) || (ns && !o->shade) || (nl && !o->lit)){ u2_cut_free(o); return -2; }
    for(int y = 0; y < h; y++){ const uint8_t *r = (const uint8_t *)src->data + (size_t)y * st;
        uint8_t *fr = o->fill ? (uint8_t *)o->fill->data + (size_t)y * o->fill->header.stride : NULL, *sr = o->shade ? (uint8_t *)o->shade->data + (size_t)y * o->shade->header.stride : NULL, *lr = o->lit ? (uint8_t *)o->lit->data + (size_t)y * o->lit->header.stride : NULL;
        for(int x = 0; x < w; x++){ float b = r[x * 4], g = r[x * 4 + 1], rd = r[x * 4 + 2], a = r[x * 4 + 3] / 255.f, L, wf = u2_cut_key((int)rd, (int)g, (int)b, &L);
            if(fr) fr[x] = (uint8_t)(a * wf * 255.f + .5f);
            if(sr) sr[x] = (uint8_t)(a * wf * (1 - L) * 255.f + .5f);
            if(lr){ lr[x * 4] = (uint8_t)b; lr[x * 4 + 1] = (uint8_t)g; lr[x * 4 + 2] = (uint8_t)rd; lr[x * 4 + 3] = (uint8_t)(a * (1 - wf) * 255.f + .5f); } } }
    if(o->fill) lv_draw_buf_invalidate_cache(o->fill, NULL); if(o->shade) lv_draw_buf_invalidate_cache(o->shade, NULL); if(o->lit) lv_draw_buf_invalidate_cache(o->lit, NULL);
    return 0;
}
