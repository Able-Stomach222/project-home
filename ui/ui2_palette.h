/* SPDX-License-Identifier: GPL-3.0-or-later */
/* ui2 cover palette: a main colour and a contrasting "pop" accent from a cover's own pixels.
 * Header-only (static functions) so ui2.c, ui2_dev.c and the host test all share one implementation.
 * Port of the browser test page's palette algorithm: letterbox trim -> 48x48 area sample -> 4-bit bins ->
 * leader clusters of real colours -> main (dominant, or the vivid pop colour when the dominant is neutral)
 * -> accent scored by OKLab distance to main x chroma x population. */
#ifndef UI2_PALETTE_H
#define UI2_PALETTE_H
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef struct { uint32_t main, accent, ground; uint8_t kind, lum; } u2_pal;   /* 0xRRGGBB each; ground = tint source for backgrounds; kind 0 colour,1 dark,2 neutral; lum = mean OKLab L * 255 */

#define U2P_N 48
#define U2P_MAXC 96

typedef struct { uint8_t r, g, b; } u2p_rgb;
typedef struct { u2p_rgb col; float pop; } u2p_cl;

static inline float u2p_dist(u2p_rgb a, u2p_rgb b){ float x = (float)a.r - b.r, y = (float)a.g - b.g, z = (float)a.b - b.b; return sqrtf(x * x + y * y + z * z); }
static inline void u2p_hsv(u2p_rgb c, float *s, float *v){ int mx = c.r > c.g ? (c.r > c.b ? c.r : c.b) : (c.g > c.b ? c.g : c.b), mn = c.r < c.g ? (c.r < c.b ? c.r : c.b) : (c.g < c.b ? c.g : c.b); *v = mx / 255.f; *s = mx ? (float)(mx - mn) / mx : 0; }
static inline int u2p_vivid(u2p_rgb c, float smin, float vmin){ float s, v; u2p_hsv(c, &s, &v); return s >= smin && v >= vmin; }
static inline float u2p_chroma(u2p_rgb c){ float s, v; u2p_hsv(c, &s, &v); return s * v; }

/* ---- letterbox trim ---- */
typedef struct { const uint32_t *p; int w, h; } u2p_img;
static inline u2p_rgb u2p_at(const u2p_img *m, int x, int y){ uint32_t q = m->p[y * m->w + x]; u2p_rgb c = { (uint8_t)(q >> 16), (uint8_t)(q >> 8), (uint8_t)q }; return c; }
/* side 0 top, 1 bottom, 2 left, 3 right; line k in from that edge; i along it */
static inline u2p_rgb u2p_line(const u2p_img *m, int side, int k, int i){
    switch(side){ case 0: return u2p_at(m, i, k); case 1: return u2p_at(m, i, m->h - 1 - k); case 2: return u2p_at(m, k, i); default: return u2p_at(m, m->w - 1 - k, i); }
}
static inline int u2p_bar(u2p_rgb c){ float s, v; u2p_hsv(c, &s, &v); return v < .12f || (v > .93f && s < .1f); }
static int u2p_uniform(const u2p_img *m, int side, int k, int n){
    u2p_rgb f = u2p_line(m, side, k, 0); if(!u2p_bar(f)) return 0;
    for(int i = 1; i < n; i++){ u2p_rgb c = u2p_line(m, side, k, i); if(abs(c.r - f.r) + abs(c.g - f.g) + abs(c.b - f.b) > 40) return 0; }
    return 1;
}
static inline int u2p_maxch(u2p_rgb c){ return c.r > c.g ? (c.r > c.b ? c.r : c.b) : (c.g > c.b ? c.g : c.b); }
static int u2p_cut(const u2p_img *m, int side, int n, int max){
    int k = 0; while(k < max && u2p_uniform(m, side, k, n)) k++;
    if(!k || k >= max) return 0;
    float barv = u2p_maxch(u2p_line(m, side, 0, 0)) / 255.f, s = 0;
    for(int i = 0; i < n; i++) s += u2p_maxch(u2p_line(m, side, k, i));
    return fabsf(s / n / 255.f - barv) >= .22f ? k : 0;
}
static void u2p_trim(const u2p_img *m, int *x0, int *y0, int *x1, int *y1){
    int w = m->w, h = m->h, t = 0, b = 0, l = 0, r = 0;
    int sides = u2p_uniform(m, 2, 0, h) && u2p_uniform(m, 3, 0, h), topbot = u2p_uniform(m, 0, 0, w) && u2p_uniform(m, 1, 0, w);
    if(!sides){ t = u2p_cut(m, 0, w, (int)(h * .4f)); b = u2p_cut(m, 1, w, (int)(h * .4f)); }
    if(!topbot){ l = u2p_cut(m, 2, h, (int)(w * .4f)); r = u2p_cut(m, 3, h, (int)(w * .4f)); }
    *x0 = l; *y0 = t; *x1 = w - r; *y1 = h - b;
}

/* ---- OKLab ---- */
static inline float u2p_lin(float c){ c /= 255.f; return c <= .04045f ? c / 12.92f : powf((c + .055f) / 1.055f, 2.4f); }
static inline void u2p_oklab(u2p_rgb c, float *L, float *A, float *B){
    float r = u2p_lin(c.r), g = u2p_lin(c.g), b = u2p_lin(c.b);
    float l = cbrtf(.4122214708f * r + .5363325363f * g + .0514459929f * b), m = cbrtf(.2119034982f * r + .6806995451f * g + .1073969566f * b), s = cbrtf(.0883024619f * r + .2817188376f * g + .6299787005f * b);
    *L = .2104542553f * l + .7936177850f * m - .0040720468f * s; *A = 1.9779984951f * l - 2.4285922050f * m + .4505937099f * s; *B = .0259040371f * l + .7827717662f * m - .8086757660f * s;
}

static u2p_rgb u2p_tonal(u2p_rgb c){
    int mx = u2p_maxch(c), mn = c.r < c.g ? (c.r < c.b ? c.r : c.b) : (c.g < c.b ? c.g : c.b);
    float d = (float)(mx - mn), h = 0, s = mx ? d / mx : 0, v = mx / 255.f;
    if(d > 0){ if(mx == c.r) h = fmodf((c.g - c.b) / d, 6.f); else if(mx == c.g) h = (c.b - c.r) / d + 2; else h = (c.r - c.g) / d + 4; if(h < 0) h += 6; }
    s *= .85f; v = v < .5f ? fminf(1.f, v + .28f) : fmaxf(0.f, v - .28f);
    float cch = v * s, x = cch * (1 - fabsf(fmodf(h, 2.f) - 1)), m = v - cch, r, g, b;
    if(h < 1){ r = cch; g = x; b = 0; } else if(h < 2){ r = x; g = cch; b = 0; } else if(h < 3){ r = 0; g = cch; b = x; }
    else if(h < 4){ r = 0; g = x; b = cch; } else if(h < 5){ r = x; g = 0; b = cch; } else { r = cch; g = 0; b = x; }
    u2p_rgb o = { (uint8_t)lrintf((r + m) * 255), (uint8_t)lrintf((g + m) * 255), (uint8_t)lrintf((b + m) * 255) }; return o;
}

static inline float u2p_enc(float v){ if(v < 0) v = 0; if(v > 1) v = 1; return 255.f * (v <= .0031308f ? 12.92f * v : 1.055f * powf(v, 1.f / 2.4f) - .055f); }
/* OKLCH -> sRGB, chroma reduced until in gamut */
static u2p_rgb u2p_oklch(float L, float C, float h){
    float r = 0, g = 0, b = 0;
    for(int i = 0; i < 40; i++){
        float a = C * cosf(h), bb = C * sinf(h);
        float l = L + .3963377774f * a + .2158037573f * bb, m = L - .1055613458f * a - .0638541728f * bb, s = L - .0894841775f * a - 1.2914855480f * bb;
        l = l * l * l; m = m * m * m; s = s * s * s;
        r = 4.0767416621f * l - 3.3077115913f * m + .2309699292f * s; g = -1.2684380046f * l + 2.6097574011f * m - .3413193965f * s; b = -.0041960863f * l - .7034186147f * m + 1.7076147010f * s;
        if(r >= -.002f && r <= 1.002f && g >= -.002f && g <= 1.002f && b >= -.002f && b <= 1.002f) break;
        C *= .93f;
    }
    u2p_rgb o = { (uint8_t)(u2p_enc(r) + .5f), (uint8_t)(u2p_enc(g) + .5f), (uint8_t)(u2p_enc(b) + .5f) }; return o;
}

/* ---- the palette ---- */
static int u2p_cmp_bin(const void *a, const void *b){ const uint32_t *x = a, *y = b; return x[0] != y[0] ? (y[0] > x[0] ? 1 : -1) : (x[1] > y[1] ? 1 : -1); }
static inline uint32_t u2p_pack(u2p_rgb c){ return ((uint32_t)c.r << 16) | ((uint32_t)c.g << 8) | c.b; }

/* argb: w x h, 0xAARRGGBB. Returns 0 on success. */
static int u2_palette(const uint32_t *argb, int w, int h, u2_pal *out){
    if(!argb || w < 8 || h < 8){ out->main = 0x444444; out->accent = 0x888888; out->ground = 0x444444; out->kind = 0; out->lum = 100; return -1; }
    u2p_img im = { argb, w, h }; int x0, y0, x1, y1; u2p_trim(&im, &x0, &y0, &x1, &y1);
    float rw = (float)(x1 - x0), rh = (float)(y1 - y0), s = rw < rh ? rw : rh, sx = x0 + (rw - s) / 2, sy = y0 + (rh - s) / 2;
    /* 48x48 area sample -> 4096 4-bit bins (sums kept so each bin yields its real mean colour) */
    static uint16_t cnt[4096]; static uint32_t sr[4096], sg[4096], sb[4096]; static uint16_t first[4096];
    memset(cnt, 0, sizeof cnt); memset(sr, 0, sizeof sr); memset(sg, 0, sizeof sg); memset(sb, 0, sizeof sb);
    static uint8_t cells[U2P_N * U2P_N][3]; int order = 0;
    for(int j = 0; j < U2P_N; j++) for(int i = 0; i < U2P_N; i++){
        float ax = sx + i * s / U2P_N, bx = sx + (i + 1) * s / U2P_N, ay = sy + j * s / U2P_N, by = sy + (j + 1) * s / U2P_N;
        int xa = (int)floorf(ax), xb = (int)ceilf(bx), ya = (int)floorf(ay), yb = (int)ceilf(by), c = 0; uint32_t r = 0, g = 0, b = 0;
        for(int y = ya; y < yb; y++) for(int x = xa; x < xb; x++){ uint32_t q = argb[(y < h ? y : h - 1) * w + (x < w ? x : w - 1)]; r += (q >> 16) & 255; g += (q >> 8) & 255; b += q & 255; c++; }
        if(!c) continue;
        int pr = (int)((r + c / 2) / c), pg = (int)((g + c / 2) / c), pb = (int)((b + c / 2) / c), k = ((pr >> 4) << 8) | ((pg >> 4) << 4) | (pb >> 4);
        cells[j * U2P_N + i][0] = (uint8_t)pr; cells[j * U2P_N + i][1] = (uint8_t)pg; cells[j * U2P_N + i][2] = (uint8_t)pb;
        if(!cnt[k]) first[k] = (uint16_t)order++;
        cnt[k]++; sr[k] += pr; sg[k] += pg; sb[k] += pb;
    }
    /* bins by count (ties: first seen) */
    static uint32_t bl[U2P_N * U2P_N][3]; int nb = 0;
    for(int k = 0; k < 4096; k++) if(cnt[k]){ bl[nb][0] = cnt[k]; bl[nb][1] = first[k]; bl[nb][2] = (uint32_t)k; nb++; }
    qsort(bl, nb, sizeof bl[0], u2p_cmp_bin);
    /* leader clustering, R = 56 */
    u2p_cl cl[U2P_MAXC]; float cc[U2P_MAXC]; int n = 0; const float tot = U2P_N * U2P_N;
    for(int q = 0; q < nb; q++){
        int k = (int)bl[q][2], c = cnt[k]; u2p_rgb col = { (uint8_t)((sr[k] * 2 + c) / (2 * c)), (uint8_t)((sg[k] * 2 + c) / (2 * c)), (uint8_t)((sb[k] * 2 + c) / (2 * c)) };
        int best = -1; float bd = 56.f;
        for(int i = 0; i < n; i++){ float d = u2p_dist(col, cl[i].col); if(d < bd){ bd = d; best = i; } }
        if(best >= 0) cc[best] += c; else if(n < U2P_MAXC){ cl[n].col = col; cc[n] = (float)c; n++; } else cc[n - 1] += c;
    }
    for(int i = 0; i < n; i++) cl[i].pop = cc[i] / tot;
    /* clusters come out already sorted by leader count, but folding changes totals: re-sort by pop */
    for(int i = 1; i < n; i++){ u2p_cl t = cl[i]; int j = i; while(j > 0 && cl[j - 1].pop < t.pop){ cl[j] = cl[j - 1]; j--; } cl[j] = t; }
    if(!n){ out->main = 0x444444; out->accent = 0x888888; out->ground = 0x444444; out->kind = 0; out->lum = 100; return -1; }
    /* rule-based main/accent (same as the builder's pickPalette):
     * dark album -> its dark colour owns the ground; neutral (white/grey) album -> the pop is the accent;
     * colourful album -> the colour that survives a heavy blur (6x6), weighted by chroma, is the main */
    float cL[U2P_MAXC], cC[U2P_MAXC], bp[U2P_MAXC];
    for(int i = 0; i < n; i++){ float A, B; u2p_oklab(cl[i].col, &cL[i], &A, &B); cC[i] = sqrtf(A * A + B * B); bp[i] = 0; }
    { const int BN = 6, sb = U2P_N / BN;
      for(int by = 0; by < BN; by++) for(int bx = 0; bx < BN; bx++){
        float r = 0, g = 0, b = 0; int cn = 0;
        for(int j = 0; j < sb; j++) for(int i = 0; i < sb; i++){ const uint8_t *q = cells[(by * sb + j) * U2P_N + bx * sb + i]; r += q[0]; g += q[1]; b += q[2]; cn++; }
        u2p_rgb m = { (uint8_t)(r / cn + .5f), (uint8_t)(g / cn + .5f), (uint8_t)(b / cn + .5f) };
        int bi = 0; float bd = 1e9f; for(int i = 0; i < n; i++){ float d = u2p_dist(m, cl[i].col); if(d < bd){ bd = d; bi = i; } }
        bp[bi] += 1.f / (BN * BN);
      } }
    float lum = 0, dk = 0, nu = 0;
    for(int i = 0; i < n; i++){ lum += cl[i].pop * cL[i]; if(cL[i] < .30f) dk += cl[i].pop; if(cC[i] < .05f) nu += cl[i].pop; }
    int kind = 0, mi = -1; float bs = -1;
    if(dk >= .5f){
        kind = 1;
        for(int i = 0; i < n; i++) if(cL[i] < .30f && cC[i] >= .03f && cl[i].pop > bs){ bs = cl[i].pop; mi = i; }
        if(mi < 0) for(int i = 0; i < n; i++) if(cL[i] < .30f && cl[i].pop > bs){ bs = cl[i].pop; mi = i; }
    }else if(nu >= .5f){
        kind = 2;
        for(int i = 0; i < n; i++) if(cC[i] < .05f && cl[i].pop > bs){ bs = cl[i].pop; mi = i; }
    }else{
        for(int i = 0; i < n; i++) if(cl[i].pop >= .02f){ float v = bp[i] * (.4f + fminf(cC[i], .2f) / .2f * .6f); if(v > bs){ bs = v; mi = i; } }
    }
    if(mi < 0) mi = 0;
    u2p_rgb mc = cl[mi].col; float L0, A0, B0; u2p_oklab(mc, &L0, &A0, &B0);
    /* accent: far from main, chromatic, and present — score = dE * sqrt(chroma + .02) * sqrt(pop) */
    int ai = -1; float as = -1;
    for(int i = 0; i < n; i++){
        if(i == mi || cl[i].pop < .003f || u2p_dist(cl[i].col, mc) <= 50.f) continue;
        float L, A, B; u2p_oklab(cl[i].col, &L, &A, &B);
        float de = sqrtf((L - L0) * (L - L0) + (A - A0) * (A - A0) + (B - B0) * (B - B0));
        float sc = de * sqrtf(cC[i] + .02f) * sqrtf(cl[i].pop);
        if(sc > as){ as = sc; ai = i; }
    }
    u2p_rgb acc = ai >= 0 ? cl[ai].col : u2p_tonal(mc);
    u2p_rgb gs = mc;
    /* ground tint source: a neutral main takes the accent's hue (clean, not muddy); a chromatic main is normalised to a clean hue/sat */
    { float Aa, Ba, La, ca; u2p_oklab(acc, &La, &Aa, &Ba); ca = sqrtf(Aa * Aa + Ba * Ba);
      u2p_rgb src = (kind == 2 && ca >= .10f) ? acc : mc; float hh, ss, vv;
      float Lm_, Am_, Bm_; u2p_oklab(mc, &Lm_, &Am_, &Bm_); float cm = sqrtf(Am_ * Am_ + Bm_ * Bm_);
      if(src.r != mc.r || src.g != mc.g || src.b != mc.b || cm >= .04f){
        int mx = u2p_maxch(src), mn = src.r < src.g ? (src.r < src.b ? src.r : src.b) : (src.g < src.b ? src.g : src.b);
        float d = (float)(mx - mn), sv = mx ? d / mx : 0; hh = 0;
        if(d > 0){ if(mx == src.r) hh = fmodf((src.g - src.b) / d, 6.f); else if(mx == src.g) hh = (src.b - src.r) / d + 2.f; else hh = (src.r - src.g) / d + 4.f; if(hh < 0) hh += 6.f; }
        if(src.r != mc.r || src.g != mc.g || src.b != mc.b){ ss = .5f; vv = .6f; } else { ss = fminf(.85f, fmaxf(.5f, sv)); vv = .55f + .45f * mx / 255.f; }
        float k = vv * ss, xx = k * (1.f - fabsf(fmodf(hh, 2.f) - 1.f)), m = vv - k, r, g, b;
        if(hh < 1){ r = k; g = xx; b = 0; } else if(hh < 2){ r = xx; g = k; b = 0; } else if(hh < 3){ r = 0; g = k; b = xx; } else if(hh < 4){ r = 0; g = xx; b = k; } else if(hh < 5){ r = xx; g = 0; b = k; } else { r = k; g = 0; b = xx; }
        gs.r = (uint8_t)((r + m) * 255.f + .5f); gs.g = (uint8_t)((g + m) * 255.f + .5f); gs.b = (uint8_t)((b + m) * 255.f + .5f);
      } }
    out->main = u2p_pack(mc); out->accent = u2p_pack(acc); out->ground = u2p_pack(gs); out->kind = (uint8_t)kind; out->lum = (uint8_t)(lum * 255.f + .5f);
    return 0;
}
#endif
