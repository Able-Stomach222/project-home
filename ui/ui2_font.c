/* SPDX-License-Identifier: GPL-3.0-or-later */
/* ui2_font: a theme's glyph sheets as an LVGL font. See ui2_font.h for the format and the size rule. */
#include "ui2_font.h"
#include "ui2_icons.h"
#include <stdio.h>
#include <string.h>

typedef struct {
    int live, crisp, cw, ch, base, gap, space, dw;   /* dw: the widest digit's ink, so digits are tabular (a ticking clock does not jitter) */
    u2_img_t pg[2];                           /* 0 = ASCII 32..127, 1 = Latin-1 160..255 */
    uint8_t bb[2][U2F_COLS * U2F_ROWS][4];    /* per glyph: ink box x0, y0, x1, y1 inside its cell (x1/y1 exclusive); x1 == x0 = a blank cell */
} sheet_t;
static sheet_t g_s[2];    /* 0 small, 1 large */

static int cell_of(uint32_t ch, int *pg){
    if(ch >= 32 && ch <= 127) { *pg = 0; return (int)ch - 32; }
    if(ch >= 160 && ch <= 255) { *pg = 1; return (int)ch - 160; }
    return -1;
}
static void s_free(sheet_t *s){ for(int p = 0; p < 2; p++) u2_img_free(&s->pg[p]); memset(s, 0, sizeof *s); }
void u2f_free(void){ s_free(&g_s[0]); s_free(&g_s[1]); }
int u2f_active(void){ return g_s[0].live || g_s[1].live; }

static void scan(sheet_t *s, int p){
    const u2_img_t *im = &s->pg[p]; int W = im->d.header.w;
    for(int i = 0; i < U2F_COLS * U2F_ROWS; i++){
        int cx = (i % U2F_COLS) * s->cw, cy = (i / U2F_COLS) * s->ch, x0 = s->cw, y0 = s->ch, x1 = 0, y1 = 0;
        for(int y = 0; y < s->ch; y++) for(int x = 0; x < s->cw; x++) if(im->buf[(size_t)(cy + y) * W + cx + x]){ if(x < x0) x0 = x; if(x + 1 > x1) x1 = x + 1; if(y < y0) y0 = y; if(y + 1 > y1) y1 = y + 1; }
        if(x1 > x0) { s->bb[p][i][0] = (uint8_t)x0; s->bb[p][i][1] = (uint8_t)y0; s->bb[p][i][2] = (uint8_t)x1; s->bb[p][i][3] = (uint8_t)y1; }
    }
}
static void s_load(sheet_t *s, int k, const char *dir, const u2_theme_t *t){
    s->cw = k ? U2F_LARGE_W : U2F_SMALL_W; s->ch = k ? U2F_LARGE_H : U2F_SMALL_H;
    int any = 0;
    for(int p = 0; p < 2; p++){
        char path[260]; snprintf(path, sizeof path, "%s/font_%c_%c.u2i", dir, k ? 'l' : 's', p ? 'b' : 'a');
        if(u2_img_load(path, &s->pg[p]) != 0) continue;
        if(s->pg[p].d.header.cf != LV_COLOR_FORMAT_A8 || s->pg[p].d.header.w != s->cw * U2F_COLS || s->pg[p].d.header.h != s->ch * U2F_ROWS){ u2_img_free(&s->pg[p]); continue; }   /* a page of the wrong size is ignored, never stretched */
        scan(s, p); any = 1;
    }
    if(!any){ s_free(s); return; }
    s->base  = t->fbase[k]  >= 0 ? t->fbase[k]  : s->ch - s->ch / 5;     /* the row the letters stand on, from the cell's top */
    s->gap   = t->fgap[k]   >= 0 ? t->fgap[k]   : (k ? 2 : 1);           /* space between letters, added to each letter's own ink width */
    s->space = t->fspace[k] >= 0 ? t->fspace[k] : s->cw / 2;            /* how wide a space is */
    for(int d = 0; d < 10; d++){ int pg, i = cell_of('0' + d, &pg); if(i >= 0 && s->pg[pg].buf){ int w = s->bb[pg][i][2] - s->bb[pg][i][0]; if(w > s->dw) s->dw = w; } }
    s->crisp = t->fcrisp; s->live = 1;
}
void u2f_load(const char *dir, const u2_theme_t *t){
    u2f_free(); if(!dir || !dir[0] || !t) return;
    s_load(&g_s[0], 0, dir, t); s_load(&g_s[1], 1, dir, t);
}

/* the font callbacks: read the live sheet each call, so a wrapper still held by an old label after a theme change falls back to the stock face instead of reading freed pixels */
static const int SQ_PCT[4] = { 100, 90, 80, 70 };
static int sq(int v, int pct){ return pct == 100 ? v : (v * pct + 50) / 100; }   /* a width at pct percent */
static bool g_dsc(const lv_font_t *f, lv_font_glyph_dsc_t *d, uint32_t ch, uint32_t next){
    (void)next; int ud = (int)(intptr_t)f->user_data, pct = SQ_PCT[ud >> 4]; sheet_t *s = &g_s[ud & 15]; int pg, i = cell_of(ch, &pg);
    if(!s->live || i < 0 || !s->pg[pg].buf) return false;
    const uint8_t *b = s->bb[pg][i]; int bw = b[2] - b[0], bh = b[3] - b[1];
    d->resolved_font = f; d->is_placeholder = 0; d->format = LV_FONT_GLYPH_FORMAT_A8; d->gid.index = ch;
    if(bw <= 0){   /* a blank cell: only a space is meant to be blank; anything else was not drawn, so the stock font draws it */
        if(ch != ' ' && ch != 0xA0) return false;
        d->adv_w = (uint16_t)sq(s->space, pct); d->box_w = 0; d->box_h = 0; d->ofs_x = 0; d->ofs_y = 0; return true;
    }
    int digit = ch >= '0' && ch <= '9';
    int w2 = pct == 100 ? bw : (sq(bw, pct) < 1 ? 1 : sq(bw, pct));
    d->box_w = (uint16_t)w2; d->box_h = (uint16_t)bh; d->ofs_y = (int16_t)(s->base - b[3]);
    if(digit){ d->adv_w = (uint16_t)sq(s->dw + s->gap, pct); d->ofs_x = (int16_t)sq((s->dw - bw) / 2, pct); }
    else { d->adv_w = (uint16_t)sq(bw + s->gap, pct); d->ofs_x = 0; }
    return true;
}
static const void *g_bmp(lv_font_glyph_dsc_t *d, lv_draw_buf_t *buf){
    const lv_font_t *f = d->resolved_font; int ud = (int)(intptr_t)f->user_data, pct = SQ_PCT[ud >> 4]; sheet_t *s = &g_s[ud & 15]; int pg, i = cell_of(d->gid.index, &pg);
    if(!s->live || i < 0 || !s->pg[pg].buf || !buf) return NULL;
    const uint8_t *b = s->bb[pg][i]; int bw = b[2] - b[0], bh = b[3] - b[1]; if(bw <= 0 || bh <= 0) return NULL;
    int w2 = pct == 100 ? bw : (sq(bw, pct) < 1 ? 1 : sq(bw, pct));
    uint32_t stride = lv_draw_buf_width_to_stride((uint32_t)w2, LV_COLOR_FORMAT_A8); int W = s->pg[pg].d.header.w;
    const uint8_t *src = s->pg[pg].buf + (size_t)((i / U2F_COLS) * s->ch + b[1]) * W + (i % U2F_COLS) * s->cw + b[0];
    if(w2 == bw){ for(int y = 0; y < bh; y++) memcpy(buf->data + (size_t)y * stride, src + (size_t)y * W, (size_t)bw); return buf; }
    for(int y = 0; y < bh; y++){   /* squeeze: each new column is the average of the source columns it covers (a box filter), so thin strokes stay visible */
        const uint8_t *r = src + (size_t)y * W; uint8_t *o = buf->data + (size_t)y * stride;
        for(int x = 0; x < w2; x++){ int a = x * bw / w2, e = (x + 1) * bw / w2; if(e <= a) e = a + 1; int sum = 0; for(int q = a; q < e; q++) sum += r[q]; o[x] = (uint8_t)(sum / (e - a)); }
    }
    return buf;
}

#define WRAP_N 128
static struct { lv_font_t f; const lv_font_t *base; int used; } g_w[WRAP_N];   /* one per (stock face, sheet, squeeze step) */
static const lv_font_t *wrap_get(const lv_font_t *base, int k, int step){
    int ud = k | (step << 4), free_i = -1;
    for(int i = 0; i < WRAP_N; i++){ if(g_w[i].used && g_w[i].base == base && (int)(intptr_t)g_w[i].f.user_data == ud) return &g_w[i].f; if(!g_w[i].used && free_i < 0) free_i = i; }
    if(free_i < 0) return NULL;
    lv_font_t *w = &g_w[free_i].f; memset(w, 0, sizeof *w);
    w->get_glyph_dsc = g_dsc; w->get_glyph_bitmap = g_bmp; w->release_glyph = NULL;
    w->line_height = base->line_height; w->base_line = base->base_line; w->subpx = 0; w->kerning = LV_FONT_KERNING_NONE;
    w->underline_position = base->underline_position; w->underline_thickness = base->underline_thickness;
    w->dsc = NULL; w->fallback = base; w->user_data = (void *)(intptr_t)ud;
    g_w[free_i].base = base; g_w[free_i].used = 1; return w;
}
const lv_font_t *u2f_wrap(const lv_font_t *base, int px){
    if(!base || !(g_s[0].live || g_s[1].live)) return base;
    int k = px <= 12 ? -1 : px <= 20 ? 0 : px <= 40 ? 1 : -1;
    if(k < 0 || !g_s[k].live) return base;
    const lv_font_t *w = wrap_get(base, k, 0); return w ? w : base;   /* never NULL in practice (fewer than 128 faces); the stock one is the safe answer */
}
int u2f_is(const lv_font_t *f){ return f && f->get_glyph_dsc == g_dsc; }
const lv_font_t *u2f_squeeze(const lv_font_t *f, int pct){
    if(!u2f_is(f)) return NULL;
    int k = (int)(intptr_t)f->user_data & 15, step = pct >= 100 ? 0 : pct >= 90 ? 1 : pct >= 80 ? 2 : 3;
    if(!g_s[k].live || g_s[k].crisp) return NULL;
    return wrap_get(f->fallback, k, step);
}
