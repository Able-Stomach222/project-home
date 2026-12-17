/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 diskOS contributors */
/* ui2: the redesigned screens, translated 1:1 from the measured HTML prototype.
 * Every number below is the prototype's own CSS pixel (500px design space); S() maps it onto the 360px panel (x0.72),
 * edges are scaled rather than sizes so neighbouring boxes stay flush. Fonts are Inter (ui2_inter_<weight>_<px>),
 * icons are the prototype's SVGs rasterised once at the exact panel size (ui2_icons.c), art is a CSS gradient
 * rasterised to the exact box (so a missing cover looks the way the prototype's placeholder does). */
#include <sys/stat.h>
#include "ui2_themes.h"
#include "lvgl/src/libs/tjpgd/tjpgd.h"
#include "lvgl/src/core/lv_obj_event_private.h"
#include "i18n.h"
#include "ui2.h"
#include "screens.h"
#include "ui2_palette.h"
#include "ui2_icons.h"
#include "ui2_cut.h"
#include "ui2_skin.h"
#include "ui2_banner.h"
#include "ui2_font.h"
#include "ui2_slots.h"
#include "theme.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "ui2_nowrite.h"
#include "credits.h"


/* cover-derived roles (the HTML builder's derived(): ground/row/surface/line over #0e0f13, muted text lifted to 4.6:1, accents lifted to 4.5:1) */
#define K_PILL   (u2r()->surf)
#define K_PILLTX (u2r()->mute)
#define K_MUTE   (u2r()->mute)
#define K_CHIP   (u2r()->text)
#define K_META   (u2r()->surf)
#define K_SBTRK  (u2r()->line)
#define K_SBTHM  (u2r()->a1)
#define K_ROWA   (u2r()->row)
#define K_ROWB   (u2r()->bg)

static const u2_data *D;
static const u2_act *A;
static void u2th_poll(lv_timer_t *t); static void u2th_reset(void);
static int g_dark; static lv_timer_t *g_th_tm;   /* g_dark: the panel is off (set once, by u2_dark, from the one place main.c darkens/lights the display) */
static void vt_dark(lv_timer_t *t){ if(!t) return; if(g_dark) lv_timer_pause(t); else lv_timer_resume(t); }
void u2_set_data(const u2_data *d){ D = d; u2th_reset(); if(!g_th_tm){ g_th_tm = lv_timer_create(u2th_poll, 250, NULL); vt_dark(g_th_tm); } }
void u2_set_actions(const u2_act *a){ A = a; }

/* ---- fonts ---------------------------------------------------------------------------------------------------- */
#define FONTS(X) \
    X(700,8) X(700,13) X(700,14) X(700,16) X(700,18) X(700,20) X(700,21) X(700,22) X(700,24) X(700,26) X(700,30) X(700,33) \
    X(600,10) X(600,11) X(600,12) X(600,13) X(600,14) X(600,15) X(600,16) X(600,21) X(600,24) X(600,26) \
    X(500,11) X(500,13) X(500,14) X(500,16) X(500,17) X(500,19) \
    X(550,52)   /* digits and a colon only: the lock screen's time */
#define X(w, p) extern const lv_font_t ui2_inter_##w##_##p;
FONTS(X)
#undef X
extern const lv_font_t *ui_font_cjk(int size);
typedef struct { int w, px; const lv_font_t *f; lv_font_t fc; int init; } fent_t;
#define X(w, p) { w, p, &ui2_inter_##w##_##p, {0}, 0 },
static fent_t FT[] = { FONTS(X) };
#undef X
/* the Inter face for a prototype font-size (css px) and weight, nearest panel size, with the CJK/symbol fallback chain */
#ifdef U2_LABEL_DUMP
int u2_fnpx;
#endif
static const lv_font_t *FN(float css, int w){
    int px = (int)lrintf(css * 0.72f), best = -1, bd = 1000;
    for(unsigned i = 0; i < sizeof FT / sizeof FT[0]; i++){
        if(FT[i].w != w) continue;
        int d = abs(FT[i].px - px); if(d < bd){ bd = d; best = (int)i; }
    }
    if(best < 0) return TF(UI_16);
    fent_t *e = &FT[best];
#ifdef U2_LABEL_DUMP
    u2_fnpx = e->px;
#endif
    if(!e->init){ e->fc = *e->f; e->fc.fallback = ui_font_cjk(e->px); e->init = 1; }
    return u2f_wrap(&e->fc, e->px);   /* the theme's own letters when it has them for this size, else the same face as ever */
}

/* for screens outside ui2.c (the volume overlay): the font for a size in real panel pixels, the theme's own letters when it has them, else the stock face */
const lv_font_t *u2_font_px(int px, int w){ return FN(px / 0.72f, w); }
/* translated text with a value put in: the template ("%d songs", "by %s") came from a language table, so it never goes through printf */
static const char *u2sub(char *b, size_t cap, const char *tpl, const char *tok, const char *val){
    const char *p = strstr(tpl, tok); if(!p){ snprintf(b, cap, "%s", tpl); return b; }
    snprintf(b, cap, "%.*s%s%s", (int)(p - tpl), tpl, val, p + strlen(tok)); return b; }
static const char *u2fmt(char *b, size_t cap, const char *tpl, int v){ char n[16]; snprintf(n, sizeof n, "%d", v); return u2sub(b, cap, tpl, "%d", n); }
static const char *u2cnt(char *b, size_t cap, int c, const char *one, const char *many){ return u2fmt(b, cap, tr(c == 1 ? one : many), c); }   /* "1 song" / "5 songs" in the active language */
/* one UTF-8 character at a time (the per-letter wave labels): byte offsets and lengths of each, up to max */
static int u8_split(const char *s, int *off, int *len, int max){ int n = 0; for(const unsigned char *p = (const unsigned char *)s; *p && n < max; ){ int l = *p < 0x80 ? 1 : *p < 0xE0 ? 2 : *p < 0xF0 ? 3 : 4; off[n] = (int)((const char *)p - s); len[n] = l; n++; p += l; } return n; }

/* ---- css-gradient art ----------------------------------------------------------------------------------------- */
typedef struct { float r, g, b, p; } stop_t;
typedef struct { int radial; float ang, cx, cy; stop_t st[8]; int n; } grad_t;
static int hexv(const char *s){ int v = 0; for(int i = 0; i < 2; i++){ char c = s[i]; v = v * 16 + (c <= '9' ? c - '0' : (c | 32) - 'a' + 10); } return v; }
static void grad_parse(const char *g, grad_t *o){
    memset(o, 0, sizeof *o);
    const char *p = strchr(g, '('); if(!p) return; p++;
    if(!strncmp(g, "radial", 6)){
        o->radial = 1; o->cx = 50; o->cy = 50;
        const char *a = strstr(p, "at "); if(a) sscanf(a + 3, "%f%% %f%%", &o->cx, &o->cy);
        p = strchr(p, ','); if(p) p++;
    } else {
        o->ang = 180;
        if(strstr(p, "deg") && (!strchr(p, '#') || strstr(p, "deg") < strchr(p, '#'))){ o->ang = (float)atof(p); p = strchr(p, ','); if(p) p++; }
    }
    while(p && *p && o->n < 8){
        const char *h = strchr(p, '#'); if(!h) break;
        stop_t *s = &o->st[o->n++];
        s->r = hexv(h + 1); s->g = hexv(h + 3); s->b = hexv(h + 5); s->p = -1;
        const char *q = h + 7; while(*q == ' ') q++;
        if(*q >= '0' && *q <= '9') s->p = (float)atof(q) / 100.f;
        const char *c = strchr(h, ','); const char *cl = strchr(h, ')');
        if(!c || (cl && cl < c)) break; p = c + 1;
    }
    for(int i = 0; i < o->n; i++) if(o->st[i].p < 0) o->st[i].p = o->n > 1 ? (float)i / (o->n - 1) : 0;
}
static void grad_at(const grad_t *g, float t, float *r, float *gg, float *b){
    if(t <= g->st[0].p){ *r = g->st[0].r; *gg = g->st[0].g; *b = g->st[0].b; return; }
    for(int i = 1; i < g->n; i++) if(t <= g->st[i].p){
        const stop_t *a = &g->st[i - 1], *c = &g->st[i]; float k = (t - a->p) / (c->p - a->p > 1e-6f ? c->p - a->p : 1e-6f);
        *r = a->r + (c->r - a->r) * k; *gg = a->g + (c->g - a->g) * k; *b = a->b + (c->b - a->b) * k; return;
    }
    const stop_t *l = &g->st[g->n - 1]; *r = l->r; *gg = l->g; *b = l->b;
}
/* the prototype's avgCol(): saturation/mid-tone weighted mean of a gradient's colour stops */
static uint32_t avg_col(const char *g){
    float R = 0, G = 0, B = 0, W = 0; const char *p = g;
    const char *endp = strchr(g, 1);
    while((p = strchr(p, '#')) && (!endp || p < endp)){
        float r = hexv(p + 1), gg = hexv(p + 3), b = hexv(p + 5), mx = fmaxf(r, fmaxf(gg, b)), mn = fminf(r, fminf(gg, b));
        float sat = (mx - mn) / (mx > 0 ? mx : 1), mid = 1 - fabsf(mx / 255.f - .55f), w = .05f + sat * sat * mid;
        R += r * w; G += gg * w; B += b * w; W += w; p += 7;
    }
    if(W <= 0) return 0x444444;
    return ((uint32_t)lrintf(R / W) << 16) | ((uint32_t)lrintf(G / W) << 8) | (uint32_t)lrintf(B / W);
}
/* real cover art: the device supplies a 148x148 ARGB image for a track path (NULL until the cover cache has it).
 * An art string is "<css gradient>\x01<track path>": the gradient is the fallback and the colour source. */
__attribute__((weak)) const uint32_t *u2dev_cover(const char *path){ (void)path; return NULL; }
/* a 64x64 thumbnail of a track's cover (ARGB), 9x lighter than the 148x148 one to read, keep and sample; *main = its main colour. build=0 only peeks (RAM or file), build=1 may make it. */
#define THUMB_N 64
__attribute__((weak)) const uint32_t *u2dev_thumb(const char *path, uint32_t *main_out, int build){ (void)path; (void)main_out; (void)build; return NULL; }
__attribute__((weak)) const lv_image_dsc_t *u2dev_hi(void){ return NULL; }   /* a sharp 360x360 decode of the playing cover, when the player has one */
static int g_cov_miss;
static void pulse_ms(lv_obj_t *o, int amt, int ms);
static void pulse(lv_obj_t *o, int amt);   /* the squash-and-stretch pop (defined with the scroll bubble below) */
static void grad_raster(const char *css, uint32_t *px, int w, int h, float rad){
    const char *sep = css ? strchr(css, 1) : NULL;
    if(sep){
        int N = 148; const uint32_t *cv = NULL;
        if(w <= THUMB_N && h <= THUMB_N && (cv = u2dev_thumb(sep + 1, NULL, 1))) N = THUMB_N;   /* what is shown is at most 64 px: sample the small copy */
        if(!cv) cv = u2dev_cover(sep + 1);
        if(cv){
            float r = rad < 0 ? fminf(w, h) / 2.f : rad;
            int ns = (int)ceilf((float)N / fminf(w, h) / 1.5f); if(ns < 1) ns = 1; if(ns > 4) ns = 4;
            for(int y = 0; y < h; y++) for(int x = 0; x < w; x++){
                float fx = x + .5f, fy = y + .5f, a = 1;
                uint32_t out = 0xff000000; float acc[3] = { 0, 0, 0 };
                for(int j = 0; j < ns; j++) for(int i = 0; i < ns; i++){          /* ns x ns bilinear taps = area average when shrinking by more than ~1.5x */
                    float sx = (x + (i + .5f) / ns) * (float)N / w - .5f, sy = (y + (j + .5f) / ns) * (float)N / h - .5f; int x0 = (int)floorf(sx), y0 = (int)floorf(sy);
                    float tx = sx - x0, ty = sy - y0; int x1 = x0 + 1, y1 = y0 + 1;
                    if(x0 < 0) x0 = 0; if(y0 < 0) y0 = 0; if(x1 > N - 1) x1 = N - 1; if(y1 > N - 1) y1 = N - 1; if(x0 > N - 1) x0 = N - 1; if(y0 > N - 1) y0 = N - 1;
                    uint32_t p00 = cv[y0 * N + x0], p10 = cv[y0 * N + x1], p01 = cv[y1 * N + x0], p11 = cv[y1 * N + x1];
                    for(int sh = 0, ch = 0; sh <= 16; sh += 8, ch++){
                        float c0 = ((p00 >> sh) & 255) * (1 - tx) + ((p10 >> sh) & 255) * tx, c1 = ((p01 >> sh) & 255) * (1 - tx) + ((p11 >> sh) & 255) * tx;
                        acc[ch] += c0 * (1 - ty) + c1 * ty;
                    }
                }
                for(int sh = 0, ch = 0; sh <= 16; sh += 8, ch++) out |= (uint32_t)lrintf(acc[ch] / (ns * ns)) << sh;
                if(r > 0){
                    float qx = fx < r ? r - fx : (fx > w - r ? fx - (w - r) : 0), qy = fy < r ? r - fy : (fy > h - r ? fy - (h - r) : 0);
                    if(qx > 0 && qy > 0){ float d = hypotf(qx, qy); a = fminf(1.f, fmaxf(0.f, r - d + .5f)); }
                }
                px[y * w + x] = ((uint32_t)lrintf(255 * a) << 24) | (out & 0xffffff);
            }
            return;
        }
        g_cov_miss = 1;
    }
    grad_t g; grad_parse(css, &g);
    if(g.n < 1){   /* no cover and no colours at all: the plain "no image" placeholder, a grey tile with a music note (never the previous song's look) */
        float rr = rad < 0 ? fminf(w, h) / 2.f : (float)rad;
        for(int y = 0; y < h; y++) for(int x = 0; x < w; x++){
            float fx = x + .5f, fy = y + .5f, a = 1;
            if(rr > 0){ float qx = fx < rr ? rr - fx : (fx > w - rr ? fx - (w - rr) : 0), qy = fy < rr ? rr - fy : (fy > h - rr ? fy - (h - rr) : 0); if(qx > 0 && qy > 0) a = fminf(1.f, fmaxf(0.f, rr - hypotf(qx, qy) + .5f)); }
            float u = fx / w, v = fy / h, hx = (u - .40f) / .13f, hy = (v - .68f) / .09f;   /* note: head (ellipse), stem, flag */
            int ink = hx * hx + hy * hy <= 1.f || (u >= .50f && u <= .555f && v >= .30f && v <= .68f) || (u > .555f && u <= .70f && v >= .30f + (u - .555f) * .9f && v <= .38f + (u - .555f) * 1.4f);
            uint32_t c = ink ? 0x6a6c78 : 0x2e2f38;
            px[y * w + x] = ((uint32_t)lrintf(255 * a) << 24) | c;
        }
        return;
    }
    float ca = cosf(g.ang * 3.14159265f / 180), sa = sinf(g.ang * 3.14159265f / 180);
    float dx = sa, dy = -ca, L = fabsf(w * dx) + fabsf(h * dy);
    float pcx = g.cx / 100.f * w, pcy = g.cy / 100.f * h;
    float R = hypotf(fmaxf(pcx, w - pcx), fmaxf(pcy, h - pcy));
    if(rad < 0) rad = fminf(w, h) / 2.f;
    for(int y = 0; y < h; y++) for(int x = 0; x < w; x++){
        float t, r, gg, b, fx = x + .5f, fy = y + .5f;
        if(g.radial) t = hypotf(fx - pcx, fy - pcy) / R;
        else t = ((fx - w / 2.f) * dx + (fy - h / 2.f) * dy) / L + .5f;
        if(t < 0) t = 0; if(t > 1) t = 1;
        grad_at(&g, t, &r, &gg, &b);
        float a = 1;
        if(rad > 0){
            float qx = fx < rad ? rad - fx : (fx > w - rad ? fx - (w - rad) : 0), qy = fy < rad ? rad - fy : (fy > h - rad ? fy - (h - rad) : 0);
            if(qx > 0 && qy > 0){ float d = hypotf(qx, qy); a = fminf(1.f, fmaxf(0.f, rad - d + .5f)); }
        }
        px[y * w + x] = ((uint32_t)lrintf(255 * a) << 24) | ((uint32_t)lrintf(r) << 16) | ((uint32_t)lrintf(gg) << 8) | (uint32_t)lrintf(b);
    }
}
/* a theme's pictures (ui2_icons.c reads the U2IM files): the background and one mask per kind of art. Loaded when the theme is set. */
enum { AK_NONE, AK_SONG, AK_ALBUM, AK_ARTIST, AK_N };
static struct { u2_img_t bg, mask[AK_N]; } g_ta; static int g_ak;   /* g_ak: the kind of the next ART_ (set by ART_K) */
static struct { u2_img_t im; char nm[12]; char dir[200]; unsigned t; } g_bdp[2]; static unsigned g_bdt; static char g_tdir[200];
static u2_theme_t g_tov_s;   /* (defined again below: the active theme's own copy) */
static void th_assets(const char *id){
    u2f_free();
    u2_img_free(&g_ta.bg); for(int k = 0; k < AK_N; k++) u2_img_free(&g_ta.mask[k]);
    for(int i = 0; i < 2; i++){ u2_img_free(&g_bdp[i].im); g_bdp[i].nm[0] = 0; g_bdp[i].t = 0; } g_tdir[0] = 0;
    char dir[200], p[260]; if(!id || u2t_dir(id, dir, sizeof dir) != 0) return;
    snprintf(g_tdir, sizeof g_tdir, "%s", dir);
    u2f_load(dir, &g_tov_s);
    snprintf(p, sizeof p, "%s/bg.u2i", dir); u2_img_load_bg(p, &g_ta.bg);
    static const char *mn[AK_N] = { NULL, "song", "album", "artist" };
    for(int k = 1; k < AK_N; k++){ snprintf(p, sizeof p, "%s/mask_%s.u2i", dir, mn[k]); u2_img_load(p, &g_ta.mask[k]); if(g_ta.mask[k].buf && g_ta.mask[k].d.header.cf != LV_COLOR_FORMAT_A8) u2_img_free(&g_ta.mask[k]); }   /* a mask is the 1-channel kind only */
}
/* per-screen backdrops: bg_<screen>.u2i, else bg.u2i, else nothing (stock). Loaded when a screen is built; the last two stay so the screen being left keeps its picture while the new one fades in. */
static const u2_img_t *bd_get(const char *scr){
    if(!scr || !g_tdir[0]) return g_ta.bg.buf ? &g_ta.bg : NULL;
    for(int i = 0; i < 2; i++) if(!strcmp(g_bdp[i].nm, scr) && !strcmp(g_bdp[i].dir, g_tdir)){ g_bdp[i].t = ++g_bdt; return g_bdp[i].im.buf ? &g_bdp[i].im : (g_ta.bg.buf ? &g_ta.bg : NULL); }
    int v = g_bdp[0].t <= g_bdp[1].t ? 0 : 1; u2_img_free(&g_bdp[v].im);
    char p[260]; snprintf(p, sizeof p, "%s/bg_%s.u2i", g_tdir, scr); int rc = u2_img_load_bg(p, &g_bdp[v].im);
    if(rc == U2_LOAD_RETRY){ g_bdp[v].nm[0] = 0; g_bdp[v].t = 0; return g_ta.bg.buf ? &g_ta.bg : NULL; }   /* the card was busy: show the plain backdrop now and look again the next time this screen is built */
        snprintf(g_bdp[v].nm, sizeof g_bdp[v].nm, "%s", scr); snprintf(g_bdp[v].dir, sizeof g_bdp[v].dir, "%s", g_tdir); g_bdp[v].t = ++g_bdt;
    return g_bdp[v].im.buf ? &g_bdp[v].im : (g_ta.bg.buf ? &g_ta.bg : NULL);
}
static int art_mask_on(int kind){ return kind > 0 && kind < AK_N && g_ta.mask[kind].buf; }
/* the mask's value at (u, v) in 0..1 (bilinear): white = the art shows */
static float mask_at(const u2_img_t *m, float u, float v){
    int w = m->d.header.w, h = m->d.header.h; float fx = u * w - .5f, fy = v * h - .5f; int x0 = (int)floorf(fx), y0 = (int)floorf(fy); float tx = fx - x0, ty = fy - y0;
    #define MP(X, Y) (m->buf[(Y < 0 ? 0 : Y >= h ? h - 1 : Y) * w + (X < 0 ? 0 : X >= w ? w - 1 : X)])
    float a = MP(x0, y0) * (1 - tx) + MP(x0 + 1, y0) * tx, b = MP(x0, y0 + 1) * (1 - tx) + MP(x0 + 1, y0 + 1) * tx; return (a * (1 - ty) + b * ty) / 255.f;
    #undef MP
}
static void grad_raster(const char *css, uint32_t *px, int w, int h, float rad);
/* art is drawn through grad_raster; with a theme mask for its kind the shape is the mask's (the corner radius is ignored) */
static void art_raster(const char *css, uint32_t *px, int w, int h, float rad, int kind){
    int mk = art_mask_on(kind); grad_raster(css, px, w, h, mk ? 0.f : rad);
    if(mk){ const u2_img_t *m = &g_ta.mask[kind]; for(int y = 0; y < h; y++) for(int x = 0; x < w; x++){ uint32_t c = px[y * w + x]; float k = mask_at(m, (x + .5f) / w, (y + .5f) / h); px[y * w + x] = ((uint32_t)lrintf(((c >> 24) & 255) * k) << 24) | (c & 0xffffff); } }
}
#define ART_CACHE 96
static struct { uint32_t key; lv_draw_buf_t *buf; const char *css; int miss; float rad; int ref; int kind; } g_art[ART_CACHE];
static int g_art_n;
static uint32_t hash_s(const char *s){ uint32_t h = 2166136261u; while(*s){ h ^= (unsigned char)*s++; h *= 16777619u; } return h; }
static int cover_ready(const char *css){ const char *sep = css ? strchr(css, 1) : NULL; return sep && u2dev_cover(sep + 1) != NULL; }
static lv_draw_buf_t *art_buf(const char *css, int w, int h, float rad, int kind){
    uint32_t key = hash_s(css) ^ ((uint32_t)w << 20) ^ ((uint32_t)h << 8) ^ (uint32_t)(rad < 0 ? 255 : (int)rad) ^ ((uint32_t)kind << 28);
    for(int i = 0; i < g_art_n; i++) if(g_art[i].key == key){
        if(g_art[i].miss && !g_art[i].css) g_art[i].css = strdup(css);
        if(g_art[i].miss && cover_ready(css)){ g_cov_miss = 0; art_raster(css, (uint32_t *)g_art[i].buf->data, w, h, rad, kind); g_art[i].miss = g_cov_miss; lv_draw_buf_invalidate_cache(g_art[i].buf, NULL); }
        return g_art[i].buf;
    }
    lv_draw_buf_t *b = lv_draw_buf_create(w, h, LV_COLOR_FORMAT_ARGB8888, 0);
    if(!b) return NULL;
    g_cov_miss = 0; art_raster(css, (uint32_t *)b->data, w, h, rad, kind);
    typeof(g_art[0]) en = { key, b, strdup(css), g_cov_miss, rad, 0, kind };   /* an own copy: the caller's string (a queue row's, the playing song's) is rewritten in place, and a re-draw once the cover arrives must still know which picture this was */
    if(g_art_n < ART_CACHE){ g_art[g_art_n++] = en; return b; }
    /* full: evict the oldest entry that no widget is showing; if every one is in use the new buffer stays private to its widget */
    for(int i = 0; i < ART_CACHE; i++) if(g_art[i].ref == 0){
        lv_draw_buf_destroy(g_art[i].buf); free((void *)g_art[i].css); memmove(&g_art[i], &g_art[i + 1], sizeof(g_art[0]) * (ART_CACHE - 1 - i)); g_art[ART_CACHE - 1] = en; return b;
    }
    return b;
}
/* covers that were not on the card when a widget was drawn show a placeholder: when the cache has one now, the same buffer is re-drawn in place and the screen repainted */
int u2_art_poll(void){
    int any = 0;
    for(int i = 0; i < g_art_n; i++){
        if(!g_art[i].miss || !g_art[i].css || !g_art[i].buf || !cover_ready(g_art[i].css)) continue;
        lv_draw_buf_t *b = g_art[i].buf; int w = b->header.w, h = b->header.h;
        if(g_art[i].key != (hash_s(g_art[i].css) ^ ((uint32_t)w << 20) ^ ((uint32_t)h << 8) ^ (uint32_t)(g_art[i].rad < 0 ? 255 : (int)g_art[i].rad) ^ ((uint32_t)g_art[i].kind << 28))) continue;   /* the text behind it changed: not this picture any more */
        g_cov_miss = 0; art_raster(g_art[i].css, (uint32_t *)b->data, w, h, g_art[i].rad, g_art[i].kind); g_art[i].miss = g_cov_miss; lv_draw_buf_invalidate_cache(b, NULL); any = 1;
    }
    if(any){ lv_obj_invalidate(lv_screen_active()); lv_obj_invalidate(lv_layer_top()); }
    return any;
}
/* a theme was set or removed: every cached picture is drawn again in place (shape from the new masks) */
static void art_retheme(void){
    for(int i = 0; i < g_art_n; i++){ if(!g_art[i].css || !g_art[i].buf) continue; lv_draw_buf_t *b = g_art[i].buf; g_cov_miss = 0;
        art_raster(g_art[i].css, (uint32_t *)b->data, b->header.w, b->header.h, g_art[i].rad, g_art[i].kind); g_art[i].miss = g_cov_miss; lv_draw_buf_invalidate_cache(b, NULL); }
    lv_obj_invalidate(lv_screen_active()); lv_obj_invalidate(lv_layer_top());
}
static int art_find(lv_draw_buf_t *b){ for(int i = 0; i < g_art_n; i++) if(g_art[i].buf == b) return i; return -1; }
static void art_del_cb(lv_event_t *e){
    lv_draw_buf_t *b = lv_event_get_user_data(e); int i = art_find(b);
    if(i >= 0){ if(g_art[i].ref > 0) g_art[i].ref--; } else lv_draw_buf_destroy(b);   /* private (uncached) buffer dies with its widget */
}

/* ---- widgets (all positions in prototype css px) ------------------------------------------------------------- */
static void plain(lv_obj_t *o){
    lv_obj_remove_style_all(o);
    lv_obj_clear_flag(o, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
}
static void bind_auto(lv_obj_t *o, uint32_t rgb, int text);
static lv_obj_t *R_(lv_obj_t *p, float x, float y, float w, float h, float r, uint32_t rgb, int opa){
    lv_obj_t *o = lv_obj_create(p); plain(o);
    int x0 = S(x), y0 = S(y), x1 = S(x + w), y1 = S(y + h);
    lv_obj_set_pos(o, x0, y0); lv_obj_set_size(o, x1 - x0, y1 - y0);
    lv_obj_set_style_radius(o, r < 0 ? LV_RADIUS_CIRCLE : S(r), 0);
    lv_obj_set_style_bg_color(o, C(rgb), 0); lv_obj_set_style_bg_opa(o, opa, 0);
    bind_auto(o, rgb, 0);
    return o;
}
/* "artist \xE2\x80\xA2 m:ss" for a row's second line. When the artist is too long for the row, the ARTIST gives way (cut with "...") and the length always stays:
 * the label used to cut its own end, and the end was the length. */
static void sub_fit(char *out, size_t cap, const char *artist, int dur_s, float css, int w, float bw){
    char suf[24]; snprintf(suf, sizeof suf, " \xE2\x80\xA2 %d:%02d", dur_s / 60, dur_s % 60);
    const lv_font_t *f = FN(css, w); int lim = S(bw) - 1;
    snprintf(out, cap, "%s%s", artist, suf);
    if(lv_text_get_width(out, strlen(out), f, 0) <= lim) return;
    int sw = lv_text_get_width(suf, strlen(suf), f, 0) + lv_text_get_width("...", 3, f, 0);
    size_t n = strlen(artist);
    while(n > 0){
        n--; while(n > 0 && ((uint8_t)artist[n] & 0xC0) == 0x80) n--;   /* back one whole UTF-8 character */
        if(lv_text_get_width(artist, (uint32_t)n, f, 0) + sw <= lim) break;
    }
    while(n > 0 && artist[n - 1] == ' ') n--;
    snprintf(out, cap, "%.*s...%s", (int)n, artist, suf);
}
static lv_obj_t *T_(lv_obj_t *p, const char *s, float css, int w, uint32_t rgb, int opa, float x, float y, float bw, float bh, lv_text_align_t al){
    lv_obj_t *l = lv_label_create(p);
    const lv_font_t *f = FN(css, w);
    int x0 = S(x), y0 = S(y), x1 = S(x + bw), y1 = S(y + bh);
#ifdef U2_LABEL_DUMP
    { extern int u2_fnpx; fprintf(stderr, "LBL\t%s\t%d\t%d\t%d\n", s, u2_fnpx, x1 - x0, (int)lv_text_get_width(s, strlen(s), f, 0)); }   /* host tool: every label with its font size and box width, for the builder's fit table */
#endif
    lv_label_long_mode_t lm = LV_LABEL_LONG_DOT;
    if(u2f_is(f) && lv_text_get_width(s, strlen(s), f, 0) > x1 - x0){   /* the theme's letters are wider than the box: squeeze them (90, 80, 70 percent) until the text fits, and if it still does not, scroll it in the theme's own letters; never the stock face, never "..." */
        const lv_font_t *g = NULL;
        for(int pct = 90; pct >= 70 && !g; pct -= 10){ const lv_font_t *q = u2f_squeeze(f, pct); if(q && lv_text_get_width(s, strlen(s), q, 0) <= x1 - x0) g = q; }
        if(g) f = g; else { const lv_font_t *q = u2f_squeeze(f, 70); if(q) f = q; lm = LV_LABEL_LONG_SCROLL_CIRCULAR; }
    }
    lv_label_set_long_mode(l, lm);
    lv_obj_set_style_text_font(l, f, 0); lv_obj_set_style_text_color(l, C(rgb), 0); lv_obj_set_style_text_opa(l, opa, 0);
    lv_obj_set_style_text_align(l, al, 0);
    lv_label_set_text(l, s);
    lv_obj_set_size(l, x1 - x0, f->line_height);
    lv_obj_set_pos(l, x0, y0 + ((y1 - y0) - f->line_height) / 2);
    return l;
}
/* a title that shrinks (down to minc) before it is cut with an ellipsis: the prototype's long-title behaviour */
static lv_obj_t *T_fit(lv_obj_t *p, const char *s, float css, float minc, int w, uint32_t rgb, int opa, float x, float y, float bw, float bh, lv_text_align_t al){
    float lim = S(bw) - 2;
    if(u2f_is(FN(css, w))) return T_(p, s, css, w, rgb, opa, x, y, bw, bh, al);   /* the theme's letters have one size per sheet: T_ squeezes or scrolls them instead of shrinking the size */
    for(; css > minc; css -= 1){ const lv_font_t *f = FN(css, w); if(lv_text_get_width(s, strlen(s), f, 0) <= lim) break; }
    return T_(p, s, css, w, rgb, opa, x, y, bw, bh, al);
}
/* every icon on screen is listed here, so a theme's icons can be swapped in place (live preview) */
static struct { lv_obj_t *o; char n[12]; int px; } g_icr[192]; static int g_icn;
static void icr_del(lv_event_t *e){ lv_obj_t *o = lv_event_get_target_obj(e); for(int i = 0; i < g_icn; i++) if(g_icr[i].o == o){ g_icr[i] = g_icr[--g_icn]; break; } }
static void icons_repoint(void){ for(int i = 0; i < g_icn; i++){ const lv_image_dsc_t *d = u2_icon(g_icr[i].n, g_icr[i].px); if(d) lv_image_set_src(g_icr[i].o, d); } }
static lv_obj_t *IC_(lv_obj_t *p, const char *n, int px, float x, float y, uint32_t rgb){
    { const lv_image_dsc_t *cs = u2_sprite(n, px); if(cs){ lv_obj_t *ci = lv_image_create(p); lv_image_set_src(ci, cs); lv_obj_set_pos(ci, S(x), S(y));
        if(skin_haskey(cs)){ lv_obj_set_style_image_recolor(ci, C(rgb), 0); lv_obj_set_style_image_recolor_opa(ci, LV_OPA_COVER, 0); } return ci; } }   /* a theme's picture for this glyph: as drawn, or tinted as a whole when it holds the fill key */   /* a theme's full-colour picture for this glyph (shown as drawn, not tinted) */
    const lv_image_dsc_t *d = u2_icon(n, px); if(!d) return NULL;
    lv_obj_t *i = lv_image_create(p);
    if(g_icn < 192 && strlen(n) < 12){ g_icr[g_icn].o = i; snprintf(g_icr[g_icn].n, 12, "%s", n); g_icr[g_icn].px = px; g_icn++; lv_obj_add_event_cb(i, icr_del, LV_EVENT_DELETE, NULL); }
    lv_image_set_src(i, d); lv_obj_set_pos(i, S(x), S(y));
    lv_obj_set_style_image_recolor(i, C(rgb), 0); lv_obj_set_style_image_recolor_opa(i, LV_OPA_COVER, 0);
    return i;
}
#define ART_K(k, ...) (g_ak = (k), ART_(__VA_ARGS__))
static lv_obj_t *ART_(lv_obj_t *p, const char *g, float x, float y, float w, float h, float r){
    int x0 = S(x), y0 = S(y), x1 = S(x + w), y1 = S(y + h), pw = x1 - x0, ph = y1 - y0;
    int kind = g_ak; g_ak = 0; lv_draw_buf_t *b = art_buf(g ? g : "linear-gradient(135deg,#444444,#222222)", pw, ph, r < 0 ? -1 : r * 0.72f, kind);
    lv_obj_t *i = lv_image_create(p);
    if(b){ int ci = art_find(b); if(ci >= 0) g_art[ci].ref++; lv_image_set_src(i, b); lv_obj_add_event_cb(i, art_del_cb, LV_EVENT_DELETE, b); }
    lv_obj_set_pos(i, x0, y0);
    return i;
}
/* ---- the mouse: one master for the finger ---------------------------------------------------------------------------------------
 * Every interactable waits for input. When it gets some it asks the master; if the mouse is free it is given to it and stays with it until that
 * interaction ends (release), and anyone else who asks meanwhile is ignored. Nothing else decides who owns a touch. A watchdog frees it when the
 * finger is up (a lost release can never lock the screen). */
enum { M_NONE, M_SWIPE, M_GRIP, M_UAGRIP, M_QSCROLL, M_WHEEL, M_FLOW, M_NOWSEEK, M_NOWPULL, M_NAV };
static struct { int who; const void *id; uint32_t t; } g_ms; static lv_timer_t *g_ms_tm;
static int mouse_down(void){ for(lv_indev_t *d = lv_indev_get_next(NULL); d; d = lv_indev_get_next(d)) if(lv_indev_get_type(d) == LV_INDEV_TYPE_POINTER) return lv_indev_get_state(d) == LV_INDEV_STATE_PRESSED; return 0; }
static uint32_t g_ms_gt;   /* the last time an interaction that is not a navigation swipe held the mouse (a row swipe, a grip drag, a scrub): main.c must not read that finger as Back / Home */
static int mouse_nonav(int who){ return who == M_SWIPE || who == M_GRIP || who == M_UAGRIP || who == M_NOWSEEK || who == M_NOWPULL; }
int u2_scrubbing(void){ return g_ms.who == M_NOWSEEK; }   /* a finger is on the Now Playing ring: the queue brain does not treat the song as ending */
static void mouse_free_now(void){ if(mouse_nonav(g_ms.who)) g_ms_gt = lv_tick_get(); g_ms.who = M_NONE; }
static void mouse_watch(lv_timer_t *t){ (void)t; if(g_ms.who == M_NONE) return; uint32_t age = lv_tick_get() - g_ms.t; if((age > 150 && !mouse_down()) || age > 10000) mouse_free_now(); }
static int mouse_free(void){ return g_ms.who == M_NONE; }
static int mouse_mine(int who, const void *id){ return g_ms.who == who && g_ms.id == id; }
static int mouse_claim(int who, const void *id){
    if(g_ms.who != M_NONE) return mouse_mine(who, id);
    if(!g_ms_tm){ g_ms_tm = lv_timer_create(mouse_watch, 60, NULL); vt_dark(g_ms_tm); }
    g_ms.who = who; g_ms.id = id; g_ms.t = lv_tick_get(); if(mouse_nonav(who)) g_ms_gt = g_ms.t; return 1;
}
static void mouse_release(int who, const void *id){ if(mouse_mine(who, id)) mouse_free_now(); }
/* main.c's navigation (Back, Home, the top menu, an unlock) moved the app to another screen while this finger was down: the finger belongs to the screen it began on,
 * so the master takes it for the navigation until it lifts, and nothing on the screen that appears can claim it (no scroll, no tap, no seek) */
void u2_mouse_nav(void){
    if(g_ms.who != M_NONE && g_ms.who != M_NAV) mouse_free_now();
    if(!g_ms_tm){ g_ms_tm = lv_timer_create(mouse_watch, 60, NULL); vt_dark(g_ms_tm); }
    g_ms.who = M_NAV; g_ms.id = NULL; g_ms.t = lv_tick_get();
}
/* a drag that never became a scroll (e.g. a vertical swipe on a horizontally paged grid) must not count as a tap */
static lv_point_t g_dn; static int g_held;   /* g_held: this touch already opened a hold menu, so its release is not a tap */
static void hit_filter(lv_event_t *e){
    lv_event_code_t c = lv_event_get_code(e);
    lv_indev_t *in = lv_indev_active(); lv_point_t p = {0, 0};
    if(in) lv_indev_get_point(in, &p);
    if(c == LV_EVENT_PRESSED){ g_dn = p; g_held = 0; }
    else if(c == LV_EVENT_CLICKED){ int dx = p.x - g_dn.x, dy = p.y - g_dn.y; if(g_held || dx * dx + dy * dy > 12 * 12 || !mouse_free()){ g_held = 0; lv_event_stop_processing(e); } }
}
static void pfx_exec(void *o, int32_t v);
/* every tap target answers with a small pop (smaller the bigger it is), then settles */
static void tap_pop(lv_event_t *e){
    lv_obj_t *o = lv_event_get_current_target(e); if(!o) return;
    int w = lv_obj_get_width(o); if(w < 8 || w >= S(330)) return;
    lv_anim_delete(o, pfx_exec); lv_obj_set_style_transform_scale(o, 256, 0);
    pulse(o, w < S(70) ? 26 : w < S(160) ? 16 : 8);
}
static void song_hold(lv_event_t *e);
static void hold_mark(lv_event_t *e){ (void)e; g_held = 1; }
static void hold(lv_obj_t *o, lv_event_cb_t cb, void *ud){ lv_obj_add_event_cb(o, hold_mark, LV_EVENT_LONG_PRESSED, NULL); lv_obj_add_event_cb(o, cb, LV_EVENT_LONG_PRESSED, ud); }
static void hit(lv_obj_t *o, lv_event_cb_t cb, void *ud){
    lv_obj_add_flag(o, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(o, hit_filter, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(o, hit_filter, LV_EVENT_CLICKED, NULL);
    lv_obj_add_event_cb(o, tap_pop, LV_EVENT_CLICKED, NULL);
    lv_obj_add_event_cb(o, cb, LV_EVENT_CLICKED, ud);
}
/* a confirmation pill on the top layer (queue adds) */
static lv_obj_t *g_toast;
static void toast_del(lv_event_t *e){ if(g_toast == lv_event_get_target(e)) g_toast = NULL; }
void u2_toast_pub(const char *msg);
static void toast_fade_exec(void *o, int32_t v){ lv_obj_set_style_opa(o, v, 0); }
static void toast_in_exec(void *o, int32_t v){ lv_obj_set_style_opa(o, v * 255 / 1000, 0); lv_obj_set_style_translate_y(o, -(1000 - v) * S(26) / 1000, 0); }   /* slides down into place while it becomes solid */
static void toast_fade_done(lv_anim_t *a){ lv_obj_delete(a->var); }
static int mini_up(void);
static void toast_pos_tick(lv_timer_t *t){   /* the pill rides just above the Now Playing island; with none up it sits where the island would be, and glides up when a song starts */
    if(!g_toast || !lv_obj_is_valid(g_toast)){ lv_timer_delete(t); return; }
    int big = lv_obj_get_height(g_toast) > S(60); if(big) return;
    int want = S(mini_up() ? 340 : 407), cur = lv_obj_get_y(g_toast), d = want - cur; if(d == 0) return;
    cur += d / 4 ? d / 4 : (d > 0 ? 1 : -1); lv_obj_set_y(g_toast, cur);
}
static void toast_show(const char *msg, int big){   /* big: a few lines that stay long enough to read (refusals name a file and a number) */
    if(g_toast){ lv_obj_delete(g_toast); g_toast = NULL; }
    int sh = 0;   /* a translated message can be longer than the pill: first a smaller size, then the tall card for a couple of lines (shorter stay than a refusal) */
#ifdef U2_LABEL_DUMP
    fprintf(stderr, "TOAST\t%d\t%d\t%s\n", (int)(lv_text_get_width(msg, strlen(msg), FN(19, 600), 0) / 0.72f), (int)(lv_text_get_width(msg, strlen(msg), FN(15, 600), 0) / 0.72f), msg);   /* host tool: how wide each message is at the two sizes (the pill holds 214) */
#endif
    if(!big){ if(lv_text_get_width(msg, strlen(msg), FN(19, 600), 0) / 0.72f > 214){ sh = 1; if(lv_text_get_width(msg, strlen(msg), FN(15, 600), 0) / 0.72f > 214){ big = 1; sh = 2; } } }
    lv_obj_t *top = lv_layer_top(); if(!top) return;
    float pw = 230; if(!big){ pw = lv_text_get_width(msg, strlen(msg), FN(sh ? 15 : 19, 600), 0) / 0.72f + 44; if(pw < 120) pw = 120; if(pw > 420) pw = 420; }   /* the pill is as wide as its words */
    lv_obj_t *p = big ? R_(top, 60, 236, 240, 76, 14, 0x000000, 215) : R_(top, 250 - pw / 2, mini_up() ? 340 : 407, pw, 44, -1, 0x000000, 170); g_toast = p; if(!big) lv_timer_create(toast_pos_tick, 16, NULL); skin_box(p, big ? "toast_big" : "toast");
    lv_obj_add_event_cb(p, toast_del, LV_EVENT_DELETE, NULL);
    lv_obj_remove_flag(p, LV_OBJ_FLAG_CLICKABLE);
    if(big) T_(p, msg, 15, 600, 0xffffff, LV_OPA_COVER, 8, 6, 224, 64, LV_TEXT_ALIGN_CENTER); else T_(p, msg, sh ? 15 : 19, 600, 0xffffff, LV_OPA_COVER, 0, 0, pw, 44, LV_TEXT_ALIGN_CENTER);
    { lv_anim_t ai; lv_anim_init(&ai); lv_anim_set_var(&ai, p); lv_anim_set_exec_cb(&ai, toast_in_exec); lv_anim_set_values(&ai, 0, 1000); lv_anim_set_duration(&ai, 260); lv_anim_set_path_cb(&ai, lv_anim_path_ease_out); lv_anim_start(&ai); }
    lv_anim_t a; lv_anim_init(&a); lv_anim_set_var(&a, p); lv_anim_set_exec_cb(&a, toast_fade_exec);
    lv_anim_set_values(&a, 255, 0); lv_anim_set_delay(&a, sh == 2 ? 2600 : big ? 5500 : 1300); lv_anim_set_duration(&a, 240);
    lv_anim_set_completed_cb(&a, toast_fade_done); lv_anim_start(&a);
}
static void u2_toast(const char *msg){ toast_show(msg, 0); }
/* error codes: a toast that reports a failure ends with a short code, so a tester's screenshot says exactly what failed */
enum { ERR_NO_GENRE = 11, ERR_EJECT = 21, ERR_EJECT_BUSY = 22, ERR_PAUSE = 23, ERR_SD_MISSING = 24, ERR_QUEUE_FULL = 31, ERR_NO_ARTIST = 41, ERR_NO_ALBUM = 42, ERR_FLAC = 51, ERR_LYRICS = 61, ERR_NET = 71 };
static void u2_toast_err(int code, const char *msg){ char b[120]; snprintf(b, sizeof b, "%s  E%02d", msg ? msg : "Error", code); toast_show(b, 0); }
/* swipe rows (the prototype's behaviour): the whole row slides with the finger over two action blocks. Right = Play next (green), left = Add to
 * queue (amber; in the queue itself: remove, red). The blocks are muted until the row is past the activation point, then vivid. */
enum { H_MINI, H_NPISL, H_UP, H_LOCK, H_DIAL, H_SONGQ, H_CHA, H_CHB, H_CHT, H_SONGA, H_N };   /* H_SONGQ = swiped right (play next), H_SONGA = swiped left (add to queue) */   /* the first-run hints, one flag each (see HINTS below) */
enum { HK_ROW, HK_Y, HK_SCALE, HK_SCROLLX, HK_LOCK, HK_ISL };
void u2_hint_mark(int h); static void hint_arm(int h, lv_obj_t *o, int kind, int a);
enum { SW_SONG, SW_ALBUM, SW_UQ, SW_MINI, SW_UA };   /* SW_MINI: the Now Playing pill - a far slide left offers to clear the queue */
static struct { lv_obj_t *row, *rv, *ga, *gz, *gai, *gzi; int sx, sy, on, armed, kind; lv_obj_t *cv; } g_sw;
static void qv_swipe(int uid, int right); static void ua_swipe(int k, int right);
static void qclear_ask(void);
static void press_fx(lv_obj_t *o); int u2_queue_active(void); void u2_queue_refresh(void);
void u2_queue_close(void); void u2_queue_open(void); void u2_queue_open_instant(void);
/* "Clear the queue?": everything but the playing song goes (played and up next) */
static lv_obj_t *g_qclr;
static void qclr_gone(lv_event_t *e){ if(g_qclr == lv_event_get_target(e)) g_qclr = NULL; }
static void qclr_no(lv_event_t *e){ (void)e; if(g_qclr){ lv_obj_t *v = g_qclr; g_qclr = NULL; lv_obj_delete_async(v); } }
static void qclr_yes(lv_event_t *e){
    if(A && A->ql_clear){ A->ql_clear(0); if(u2_queue_active()) u2_queue_refresh(); }
    else if(A && D && A->ql_remove){
        int hn = A->uh_n ? A->uh_n() : 0, nu = A->uq_n ? A->uq_n() : 0, pi = D->now >= 0 ? hn : -1, total = hn + (pi >= 0 ? 1 : 0) + nu;
        for(int k = total - 1; k >= 0; k--) if(k != pi) A->ql_remove(k);
        if(u2_queue_active()) u2_queue_refresh();
    }
    u2_toast(tr("Queue cleared")); qclr_no(e);
}
static void qclear_ask(void){
    if(g_qclr) return; lv_obj_t *top = lv_layer_top(); if(!top) return;
    lv_obj_t *v = R_(top, 0, 0, 500, 500, 0, u2r()->bg, 236); g_qclr = v; lv_obj_add_flag(v, LV_OBJ_FLAG_CLICKABLE); lv_obj_add_event_cb(v, qclr_gone, LV_EVENT_DELETE, NULL);
    hit(v, qclr_no, NULL);
    T_(v, tr("Clear the queue?"), 30, 700, K_LIGHT, LV_OPA_COVER, 50, 150, 400, 40, LV_TEXT_ALIGN_CENTER);
    T_(v, tr("Everything except the playing song"), 19, 500, K_MUTE, LV_OPA_COVER, 50, 200, 400, 26, LV_TEXT_ALIGN_CENTER);
    lv_obj_t *n = R_(v, 78, 262, 160, 62, 31, K_PILL, LV_OPA_COVER); skin_box(n, "poprow"); T_(n, "Cancel", 22, 700, K_PILLTX, LV_OPA_COVER, 0, 0, 160, 62, LV_TEXT_ALIGN_CENTER); hit(n, qclr_no, NULL); press_fx(n);
    lv_obj_t *y = R_(v, 262, 262, 160, 62, 31, 0xff5252, LV_OPA_COVER); T_(y, tr("Clear"), 22, 700, 0xffffff, LV_OPA_COVER, 0, 0, 160, 62, LV_TEXT_ALIGN_CENTER); hit(y, qclr_yes, NULL); press_fx(y);
}
static void sw_commit(int kind, int idx, int right){
    if(!A) return;
    if(kind == SW_SONG || kind == SW_ALBUM) u2_hint_mark(right ? H_SONGQ : H_SONGA);
    if(kind == SW_MINI) u2_hint_mark(H_MINI);
    if(kind == SW_SONG){
        if(right){ if(A->qnext){ A->qnext(idx); u2_toast(tr("Playing next")); } }
        else if(A->qadd){ A->qadd(idx); u2_toast(tr("Added to queue")); }
    } else if(kind == SW_ALBUM){
        if(right){ if(A->qnext_album){ A->qnext_album(idx); u2_toast(tr("Album plays next")); } }
        else if(A->qadd_album){ A->qadd_album(idx); u2_toast(tr("Album added to queue")); }
    } else if(kind == SW_UA){
        ua_swipe(idx, right);
    } else if(kind == SW_UQ){
        qv_swipe(idx, right);
    } else if(kind == SW_MINI){
        qclear_ask();
    }
}
static void rvfade_exec(void *o, int32_t v){ lv_obj_set_style_opa(o, v, 0); }
static void sw_tx_exec(void *o, int32_t v){ lv_obj_set_style_translate_x((lv_obj_t *)o, v, 0); }
static void sw_del(lv_event_t *e){ lv_obj_t *t = lv_event_get_target_obj(e); if(g_sw.cv == t) g_sw.cv = NULL; if(g_sw.rv == t) g_sw.rv = g_sw.ga = g_sw.gz = g_sw.gai = g_sw.gzi = NULL; if(g_sw.row == t){ g_sw.row = NULL; g_sw.on = 0; } }
static void sw_release_row(int from){   /* the row glides home; the action blocks go with it */
    lv_obj_t *row = g_sw.row, *rv = g_sw.rv; if(!row) return;
    lv_anim_delete(row, sw_tx_exec);
    lv_anim_t an; lv_anim_init(&an); lv_anim_set_var(&an, row); lv_anim_set_exec_cb(&an, sw_tx_exec); lv_anim_set_values(&an, from, 0);
    lv_anim_set_duration(&an, 280); lv_anim_set_path_cb(&an, lv_anim_path_ease_out); lv_anim_start(&an);
    if(rv) lv_obj_delete_delayed(rv, 300);
    if(g_sw.cv){ lv_obj_delete_delayed(g_sw.cv, 300); g_sw.cv = NULL; }
    g_sw.rv = g_sw.ga = g_sw.gz = g_sw.gai = g_sw.gzi = NULL; g_sw.on = 0;
}
static uint32_t g_sw_t;   /* the last time a row swipe was in progress: the main loop must not read that finger as a navigation swipe */
int u2_row_swiped(void){ return (g_sw_t && lv_tick_elaps(g_sw_t) < 500) || mouse_nonav(g_ms.who) || (g_ms_gt && lv_tick_elaps(g_ms_gt) < 500); }
static int mp_active(void);
static void sw_open(lv_obj_t *row, int kind){   /* the opaque backing and the two action blocks (green: play next, red or orange: the other way) that a row slides over */
    lv_obj_t *par = lv_obj_get_parent(row); int w = lv_obj_get_width(row), hh = lv_obj_get_height(row);
    {   /* the sliding row is opaque (the prototype's .sw.drag .sc): a backing child, so the row's own look is never touched and nothing is left to restore */
        lv_color_t bc = C(K_BG); for(lv_obj_t *q = par; q; q = lv_obj_get_parent(q)) if(lv_obj_get_style_bg_opa(q, 0) == 255){ bc = lv_obj_get_style_bg_color(q, 0); break; }
        lv_obj_t *cv = lv_obj_create(row); lv_obj_remove_style_all(cv); lv_obj_set_size(cv, w, hh); lv_obj_set_pos(cv, 0, 0); lv_obj_remove_flag(cv, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_style_bg_color(cv, bc, 0); lv_obj_set_style_bg_opa(cv, LV_OPA_COVER, 0); lv_obj_set_style_radius(cv, kind == SW_MINI ? S(29) : 3, 0); lv_obj_move_to_index(cv, 0); g_sw.cv = cv; lv_obj_add_event_cb(cv, sw_del, LV_EVENT_DELETE, NULL); }
    g_sw.on = 1; g_sw.rv = lv_obj_create(par); lv_obj_remove_style_all(g_sw.rv); lv_obj_add_event_cb(g_sw.rv, sw_del, LV_EVENT_DELETE, NULL);
    lv_obj_set_pos(g_sw.rv, lv_obj_get_x(row), lv_obj_get_y(row)); lv_obj_set_size(g_sw.rv, w, hh);
    lv_obj_remove_flag(g_sw.rv, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_move_to_index(g_sw.rv, lv_obj_get_index(row));   /* just under the row */
    g_sw.ga = lv_obj_create(g_sw.rv); g_sw.gz = lv_obj_create(g_sw.rv);
    lv_obj_t *bl[2] = { g_sw.ga, g_sw.gz };
    for(int k = 0; k < 2; k++){
        lv_obj_remove_style_all(bl[k]); lv_obj_set_size(bl[k], w, hh); lv_obj_set_pos(bl[k], 0, 0); lv_obj_set_style_radius(bl[k], kind == SW_MINI ? S(29) : 3, 0);
        lv_obj_set_style_bg_opa(bl[k], LV_OPA_COVER, 0); lv_obj_remove_flag(bl[k], LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    }
    const char *n2 = kind == SW_UQ || kind == SW_UA || kind == SW_MINI ? "trash" : "qend";
    const lv_image_dsc_t *t1 = u2_sprite("qnext", 22), *t2 = u2_sprite(n2, 22);   /* a theme's glyphs (tinted as a whole only when they hold the fill key), else the stock ones */
    const lv_image_dsc_t *i1 = t1 ? t1 : u2_icon("qnext", 22), *i2 = t2 ? t2 : u2_icon(n2, 22);
    g_sw.gai = lv_image_create(g_sw.ga); if(i1) lv_image_set_src(g_sw.gai, i1); lv_obj_set_pos(g_sw.gai, S(18), (hh - 22) / 2);
    g_sw.gzi = lv_image_create(g_sw.gz); if(i2) lv_image_set_src(g_sw.gzi, i2); lv_obj_set_pos(g_sw.gzi, w - S(18) - 22, (hh - 22) / 2);
    lv_obj_set_style_image_recolor_opa(g_sw.gai, !t1 || skin_haskey(t1) ? LV_OPA_COVER : LV_OPA_TRANSP, 0); lv_obj_set_style_image_recolor_opa(g_sw.gzi, !t2 || skin_haskey(t2) ? LV_OPA_COVER : LV_OPA_TRANSP, 0);

}
static void sw_ev(lv_event_t *e){
    lv_event_code_t c = lv_event_get_code(e); lv_indev_t *in = lv_indev_active(); if(!in) return;
    lv_obj_t *row = lv_event_get_current_target_obj(e); int ud = (int)(intptr_t)lv_event_get_user_data(e), kind = ud >> 24, idx = ud & 0xffffff;
    lv_point_t p; lv_indev_get_point(in, &p);
    if(c == LV_EVENT_PRESSED){ g_sw.sx = p.x; g_sw.sy = p.y; if(g_sw.on) sw_release_row(0); g_sw.row = p.x < 70 ? NULL : row; g_sw.on = 0; g_sw.armed = 0; g_sw.kind = kind; }   /* the left edge belongs to Back */
    else if(c == LV_EVENT_PRESSING && g_sw.row == row){
        int dx = p.x - g_sw.sx, dy = p.y > g_sw.sy ? p.y - g_sw.sy : g_sw.sy - p.y, adx = dx < 0 ? -dx : dx;
        if(!g_sw.on && adx > 12 && adx > dy * 3 / 2 && !(kind == SW_MINI && mp_active()) && mouse_claim(M_SWIPE, row)){
            sw_open(row, kind);
        }
        if(g_sw.on) g_sw_t = lv_tick_get();
        if(g_sw.on && g_sw.rv){
            int lim = S(kind == SW_MINI ? 190 : kind == SW_UQ || kind == SW_UA ? 220 : 170), thr = S(kind == SW_MINI ? 130 : kind == SW_UQ || kind == SW_UA ? 112 : 82), x = dx > lim ? lim : dx < -lim ? -lim : dx;
            if(kind == SW_MINI && x > 0) x = 0;   /* one way only: left, a long way */
            lv_obj_set_style_translate_x(row, x, 0);
            int armed = (x < 0 ? -x : x) >= thr;
            if(x > 0){ lv_obj_remove_flag(g_sw.ga, LV_OBJ_FLAG_HIDDEN); lv_obj_add_flag(g_sw.gz, LV_OBJ_FLAG_HIDDEN); }
            else if(x < 0){ lv_obj_add_flag(g_sw.ga, LV_OBJ_FLAG_HIDDEN); lv_obj_remove_flag(g_sw.gz, LV_OBJ_FLAG_HIDDEN); }
            lv_obj_set_style_bg_color(g_sw.ga, C(armed ? 0x3bd524 : 0x2a4d29), 0); lv_obj_set_style_image_recolor(g_sw.gai, C(armed ? 0x0b1a0b : 0xb9dcb7), 0);
            int red = kind == SW_UQ || kind == SW_UA || kind == SW_MINI; uint32_t zc = red ? (armed ? 0xff5252 : 0x5a2c2c) : (armed ? 0xff9f1a : 0x5d4421), zi = red ? (armed ? 0xffffff : 0xe9bcbc) : (armed ? 0x1a1004 : 0xe2cba6);
            lv_obj_set_style_bg_color(g_sw.gz, C(zc), 0); lv_obj_set_style_image_recolor(g_sw.gzi, C(zi), 0);
            g_sw.armed = armed ? (x > 0 ? 1 : -1) : 0;
        }
    } else if((c == LV_EVENT_RELEASED || c == LV_EVENT_PRESS_LOST) && g_sw.row == row){
        mouse_release(M_SWIPE, row);
        if(!g_sw.on){ g_sw.row = NULL; return; }
        int from = (int)lv_obj_get_style_translate_x(row, 0), armed = g_sw.armed; lv_obj_t *rvf = g_sw.rv;
        g_sw_t = lv_tick_get();
        sw_release_row(from); g_sw.row = NULL;
        if(rvf && c == LV_EVENT_RELEASED && armed < 0 && (kind == SW_UQ || kind == SW_UA)){ lv_anim_t fa; lv_anim_init(&fa); lv_anim_set_var(&fa, rvf); lv_anim_set_exec_cb(&fa, rvfade_exec); lv_anim_set_values(&fa, 255, 0); lv_anim_set_duration(&fa, 170); lv_anim_start(&fa); }   /* a deleted row flies out: its red block leaves with it, not half a second later */
        if(c == LV_EVENT_RELEASED && armed){
            pulse(row, 26);
            for(uint32_t ci = 0; ci < lv_obj_get_child_count(row); ci++){ lv_obj_t *ch = lv_obj_get_child(row, ci); if(lv_obj_check_type(ch, &lv_image_class)){ pulse_ms(ch, 40, 150); break; } }   /* the cover pops too, and is back first */
            sw_commit(kind, idx, armed > 0);
        }   /* the row pops as it drifts home, and is back to size when it arrives */
    }
}
static void swipe_attach(lv_obj_t *row, int kind, int idx){
    void *ud = (void *)(intptr_t)((kind << 24) | idx);
    lv_obj_add_event_cb(row, sw_ev, LV_EVENT_PRESSED, ud); lv_obj_add_event_cb(row, sw_ev, LV_EVENT_PRESSING, ud);
    lv_obj_add_event_cb(row, sw_ev, LV_EVENT_RELEASED, ud); lv_obj_add_event_cb(row, sw_ev, LV_EVENT_PRESS_LOST, ud);
    lv_obj_add_event_cb(row, sw_del, LV_EVENT_DELETE, NULL);
}
static uint32_t mixh(uint32_t a, int pct){   /* a*pct + 0b0c0f*(1-pct), the prototype's mixHex(a,'#0b0c0f',p) */
    int r = ((a >> 16) & 255) * pct / 100 + 11 * (100 - pct) / 100, g = ((a >> 8) & 255) * pct / 100 + 12 * (100 - pct) / 100, b = (a & 255) * pct / 100 + 15 * (100 - pct) / 100;
    return (uint32_t)(r << 16 | g << 8 | b);
}
/* palette of a track's real cover (cached per path; 8 entries): main + contrast "pop" accent. ok=0 until the cover cache has it. */
static int u2_cover_pal(const char *path, u2_pal *out){
    static struct { char path[300]; u2_pal p; unsigned age; } C[8]; static unsigned clk;
    if(!path || !path[0]) return 0;
    for(int i = 0; i < 8; i++) if(C[i].age && !strcmp(C[i].path, path)){ C[i].age = ++clk; *out = C[i].p; return 1; }
    const uint32_t *cv = u2dev_cover(path); if(!cv) return 0;
    int v = 0; for(int i = 0; i < 8; i++){ if(!C[i].age){ v = i; break; } if(C[i].age < C[v].age) v = i; }
    u2_palette(cv, 148, 148, &C[v].p); snprintf(C[v].path, sizeof C[v].path, "%s", path); C[v].age = ++clk; *out = C[v].p; return 1;
}
/* the cover every colour comes from: the playing song's, or (on an album / artist page) that page's own art */
static const char *g_tg;
static const char *theme_g(void){ return g_tg ? g_tg : (D && D->now >= 0 ? D->songs[D->now].g : NULL); }
/* Which albums an artist is on: an album counts when ANY song on it credits the artist (credits.h), not only when the album's one stored artist name equals it.
 * alb_prep(a) fills the table once per page build; alb_of(j) reads it. */
static uint8_t *g_abt; static int g_abn;
static void alb_prep(const u2_artist *a){
    if(!D) return; lv_free(g_abt); g_abt = NULL; g_abn = D->n_albums > 0 ? D->n_albums : 0;
    if(!g_abn || !a || !a->name){ g_abn = 0; return; }
    g_abt = lv_malloc((size_t)g_abn); if(!g_abt){ g_abn = 0; return; } memset(g_abt, 0, (size_t)g_abn);
    for(int j = 0; j < g_abn; j++) if(D->albums[j].artist && cr_has(D->albums[j].artist, a->name)) g_abt[j] = 1;
    for(int i = 0; i < D->n_songs; i++){ const u2_song *sg = &D->songs[i]; if(sg->ai >= 0 && sg->ai < g_abn && !g_abt[sg->ai] && sg->artist && cr_has(sg->artist, a->name)) g_abt[sg->ai] = 1; }
}
static int alb_of(int j){ return g_abt && j >= 0 && j < g_abn && g_abt[j]; }
/* the artist a credit line opens: its first credited artist that has a page (a song by "A; B" opens A) */
static int art_for_credit(const char *credit){
    if(!D || !credit) return -1;
    char t[24][128]; int n = cr_split(credit, &t[0][0], 24, 128);
    for(int k = 0; k < n; k++) for(int i = 0; i < D->n_artists; i++) if(D->artists[i].name && !strcasecmp(D->artists[i].name, t[k])) return i;
    return -1;
}
/* the cover to theme an artist page by: its own picture if it has a real one, else its first album's cover */
static const char *artist_theme_g(int ri){
    if(!D || ri < 0 || ri >= D->n_artists) return NULL; const u2_artist *a = &D->artists[ri];
    if(a->g && strchr(a->g, 1)) return a->g;
    alb_prep(a); for(int i = 0; i < D->n_albums; i++) if(alb_of(i) && D->albums[i].g && strchr(D->albums[i].g, 1)) return D->albums[i].g;
    return NULL;
}
/* dark cover (mean lightness < .40): overlay buttons turn light glass instead of dark */
int cur_dark_cover(void){
    const char *g = theme_g(), *sep = g ? strchr(g, 1) : NULL; u2_pal p;
    return sep && u2_cover_pal(sep + 1, &p) && p.lum < 102;
}
/* an accent made safe for the dark UI: lifted toward white (hue kept) to 4.5:1 on the ground, then half of the saturation the lift washed out
 * is put back, never dropping below 3.4:1; a near-grey accent returns `neutral` (same as the builder's liftSat) */
static float lin_(int v){ float c = v / 255.f; return c <= .03928f ? c / 12.92f : powf((c + .055f) / 1.055f, 2.4f); }
static float lum_(uint32_t c){ return .2126f * lin_((c >> 16) & 255) + .7152f * lin_((c >> 8) & 255) + .0722f * lin_(c & 255); }
static float cr_(uint32_t a, uint32_t b){ float x = lum_(a), y = lum_(b); if(x < y){ float t = x; x = y; y = t; } return (x + .05f) / (y + .05f); }
static uint32_t tow_(uint32_t c, float t){ int r = (c >> 16) & 255, g = (c >> 8) & 255, b = c & 255; r += (int)lrintf((255 - r) * t); g += (int)lrintf((255 - g) * t); b += (int)lrintf((255 - b) * t); return (uint32_t)(r << 16 | g << 8 | b); }
static void hsv_(uint32_t c, float *h, float *s, float *v){
    float r = (c >> 16) & 255, g = (c >> 8) & 255, b = c & 255, mx = fmaxf(r, fmaxf(g, b)), mn = fminf(r, fminf(g, b)), d = mx - mn, hh = 0;
    if(d > 0){ if(mx == r) hh = fmodf((g - b) / d, 6.f); else if(mx == g) hh = (b - r) / d + 2; else hh = (r - g) / d + 4; if(hh < 0) hh += 6; }
    *h = hh; *s = mx > 0 ? d / mx : 0; *v = mx / 255.f;
}
static uint32_t hsv2_(float h, float s, float v){
    float k = v * s, x = k * (1 - fabsf(fmodf(h, 2.f) - 1)), m = v - k, r, g, b;
    if(h < 1){ r = k; g = x; b = 0; } else if(h < 2){ r = x; g = k; b = 0; } else if(h < 3){ r = 0; g = k; b = x; } else if(h < 4){ r = 0; g = x; b = k; } else if(h < 5){ r = x; g = 0; b = k; } else { r = k; g = 0; b = x; }
    int R = (int)lrintf((r + m) * 255), G = (int)lrintf((g + m) * 255), B = (int)lrintf((b + m) * 255);
    return (uint32_t)(R << 16 | G << 8 | B);
}
static uint32_t acc_on(uint32_t c, uint32_t bg){
    uint32_t lf = c; for(int i = 0; i < 16 && cr_(lf, bg) < 4.5f; i++) lf = tow_(lf, .14f);
    float ho, so, vo, hl, sl, vl; hsv_(c, &ho, &so, &vo); hsv_(lf, &hl, &sl, &vl);
    if(so <= sl + .005f) return lf;
    for(float sa = (so + sl) / 2; sa > sl + .005f; sa -= .02f){
        float v = vl; uint32_t o = hsv2_(hl, sa, v);
        for(int i = 0; i < 34 && cr_(o, bg) < 3.4f && v < 1.f; i++){ v = fminf(1.f, v + .03f); o = hsv2_(hl, sa, v); }
        if(cr_(o, bg) >= 3.4f) return o;
    }
    return lf;
}
static uint32_t mixc(uint32_t a, uint32_t b, float t){
    int r = (int)lrintf(((a >> 16) & 255) * (1 - t) + ((b >> 16) & 255) * t), g = (int)lrintf(((a >> 8) & 255) * (1 - t) + ((b >> 8) & 255) * t), bl = (int)lrintf((a & 255) * (1 - t) + (b & 255) * t);
    return (uint32_t)(r << 16 | g << 8 | bl);
}
/* roles of one song's cover; returns 0 (stock dark roles) while its palette is not ready */
static int roles_base(const char *g, u2_roles *o, uint32_t base, float bo){
    const char *sep = g ? strchr(g, 1) : NULL; u2_pal p;
    if(g && !sep){ uint32_t a = avg_col(g); p.main = p.accent = p.ground = a; p.kind = 2; p.lum = 128; }   /* a gradient-only art: its average colour is all there is */
    else if(!(sep && u2_cover_pal(sep + 1, &p))){
        o->bg = 0x15161b; o->row = 0x1f212c; o->surf = 0x25283a; o->line = 0x2c2f40; o->text = 0xf2f3f8; o->mute = 0xa3a8c0; o->a1 = o->a2 = 0xf0f1f6; return 0; }
    o->bg = mixc(base, p.ground, .14f * bo); o->row = mixc(base, p.ground, .21f * bo); o->surf = mixc(base, p.ground, .29f * bo); o->line = mixc(base, p.ground, fminf(.8f, .36f * bo));
    o->text = 0xf2f3f8;
    uint32_t m = mixc(o->text, o->bg, .38f); for(int i = 0; i < 16 && cr_(m, o->bg) < 4.6f; i++) m = tow_(m, .14f);
    o->mute = m; o->a1 = acc_on(p.accent, o->bg); o->a2 = acc_on(p.main, o->bg);
    return 1;
}
/* ---- a loaded theme (ui2_themes.c reads and validates it; this is the one place it is applied) ----------------------------------------
 * g_tov NULL = the default adaptive look. Adaptive themes shape the cover-driven result (depth, base, accent, any listed role); fixed themes ARE the colours.
 * g_tov_ser changes whenever the theme does, so the eased goal is recomputed and the whole UI crossfades (see th_ser in the tick). */
const u2_theme_t *g_tov;
static u2_theme_t g_tov_s; static int g_tov_ser;
static int th_ser(void){ return (D ? D->now_ser * 31 + D->now_col_ser : 0) + g_tov_ser * 7919; }
static void th_icons(void){ char dir[200]; if(g_tov && u2t_dir(g_tov_s.id, dir, sizeof dir - 8) == 0){ strcat(dir, "/icons"); u2_icons_use(dir); }   /* the folder need not exist: an atlas-only theme has none */ else u2_icons_use(NULL); icons_repoint(); }
int u2_theme_crisp(void);
static void th_set(const u2_theme_t *t){ skin_theme_changed(); if(t){ g_tov_s = *t; g_tov = &g_tov_s; } else g_tov = NULL; g_tov_ser++; th_icons(); th_assets(g_tov ? g_tov_s.id : NULL); art_retheme(); }
int u2_theme_crisp(void){ return g_tov && g_tov->crisp; }   /* the active theme asks for crisp pictures (pixel art) */
static uint32_t th_mute(uint32_t text, uint32_t bg){ uint32_t m = mixc(text, bg, .38f); for(int i = 0; i < 16 && cr_(m, bg) < 4.6f; i++) m = mixc(m, text, .14f); return m; }
static void th_fixed(const u2_theme_t *t, u2_roles *o){
    uint32_t *a = (uint32_t *)o; const uint32_t bg = t->c[U2T_BG]; a[0] = bg;
    const int dark = cr_(bg, 0xffffff) < cr_(bg, 0x000000);
    const uint32_t text = t->have[U2T_TEXT] ? t->c[U2T_TEXT] : dark ? 0xf2f3f8 : 0x15161b;
    const float k[3] = { .06f, .12f, .20f };
    for(int i = U2T_ROW; i <= U2T_LINE; i++) a[i] = t->have[i] ? t->c[i] : mixc(bg, text, k[i - U2T_ROW]);
    a[U2T_TEXT] = text; a[U2T_MUTE] = t->have[U2T_MUTE] ? t->c[U2T_MUTE] : th_mute(text, bg);
    a[U2T_A1] = t->have[U2T_A1] ? t->c[U2T_A1] : t->has_accent ? acc_on(t->accent, bg) : text;
    a[U2T_A2] = t->have[U2T_A2] ? t->c[U2T_A2] : a[U2T_A1];
}
static void th_over(const u2_theme_t *t, u2_roles *o){
    uint32_t *a = (uint32_t *)o;
    if(t->has_accent) a[U2T_A1] = a[U2T_A2] = acc_on(t->accent, a[U2T_BG]);
    for(int i = 0; i < U2T_NROLE; i++) if(t->have[i]) a[i] = t->c[i];
    if(t->have[U2T_TEXT] && !t->have[U2T_MUTE]) a[U2T_MUTE] = th_mute(a[U2T_TEXT], a[U2T_BG]);
}
static int roles_of(const char *g, u2_roles *o){
    const u2_theme_t *t = g_tov;
    if(t && t->fixed){ th_fixed(t, o); return 1; }
    int ok = roles_base(g, o, t && t->has_base ? t->base : 0x0e0f13, t ? t->depth / 100.f : 1.f);
    if(t) th_over(t, o);
    return ok;
}
/* ---- the theme: one living set of colours that eases toward a goal --------------------------------------------------------------
 * Each screen says where its colours come from (g_tg: an album / artist page's art, the carousel's centred album; NULL = the playing song). The goal is that
 * source's roles. `g_cur` is what is on screen: every frame it moves a little toward the goal, and everything that was painted in a role colour is bound to it
 * (rects, labels, arcs, the glow, the menu highlight), so the whole UI fades together without any screen being rebuilt. New screens build in g_cur. */
static uint32_t g_goal_first; static u2_roles g_cur, g_goal; static int g_cinit, g_goal_ok, g_goal_ser = -1; static const char *g_goal_src; static uint32_t g_goal_t; static float g_cf[8][3];
/* the kept theme is applied at the first frame, which after a flash can come before the card is mounted: its pictures, font and pieces all live on the card, so they failed to load while the
 * theme itself (kept in flash) was still marked as chosen. Once the card shows the theme's folder, the theme is applied again, exactly as choosing it would. */
static int g_thwait;
static int th_card_has(const char *id){
    char d[200], p[260]; struct stat st; if(!id || u2t_dir(id, d, sizeof d) != 0) return 1;
    snprintf(p, sizeof p, "%s/theme.json", d); if(!u2t_card_begin()) return 0;
    int ok = stat(p, &st) == 0; u2t_card_end(); return ok;
}
static void u2th_init(void){
    static int booted; if(!booted){ booted = 1; if(u2t_kept(&g_tov_s)){ g_tov = &g_tov_s; th_icons(); th_assets(g_tov_s.id); g_thwait = !th_card_has(g_tov_s.id); } }   /* the kept theme, from flash: works with no card */
    const char *src = theme_g(); int ok = roles_of(src, &g_goal); if(!src) ok = 1;
    g_goal_src = src; g_goal_ser = th_ser(); g_goal_ok = ok; g_goal_t = lv_tick_get();
    g_cur = g_goal; g_cinit = 1; for(int i = 0; i < 8; i++) for(int k = 0; k < 3; k++) g_cf[i][k] = (float)((((uint32_t *)&g_cur)[i] >> (16 - 8 * k)) & 255);
}
static void u2th_reset(void){ g_cinit = 0; }
const u2_roles *u2r(void){ if(!g_cinit) u2th_init(); return &g_cur; }
static uint32_t ground(void){ return u2r()->bg; }
/* bindings: object + which role paints it. Added when something is built in a role colour; dropped when the object dies. */
typedef struct { lv_obj_t *o; uint8_t kind, r1, r2; } bind_t;   /* kind 0 bg, 1 image recolour, 2 highlight gradient (r1 -> r2), 3 arc main, 4 arc indicator, 5 text */
static bind_t g_bd[320]; static int g_bdn; int g_nobind; static lv_grad_dsc_t g_hfg[2], g_fg[2];   /* g_fg: the lists' top/bottom fades (kind 8) */   /* kind 7: the artist page's edge fades (stops follow the ground) */
static void bind_del(lv_event_t *e){ lv_obj_t *o = lv_event_get_target_obj(e); for(int i = 0; i < g_bdn; ){ if(g_bd[i].o == o) g_bd[i] = g_bd[--g_bdn]; else i++; } }
void u2_bind(lv_obj_t *o, int kind, int r1, int r2){ if(g_nobind || !o || g_bdn >= 320) return; g_bd[g_bdn++] = (bind_t){ o, (uint8_t)kind, (uint8_t)r1, (uint8_t)r2 }; lv_obj_add_event_cb(o, bind_del, LV_EVENT_DELETE, NULL); }
static void bind_auto(lv_obj_t *o, uint32_t rgb, int text){
    if(g_nobind) return; const uint32_t *a = (const uint32_t *)u2r();
    for(int i = 0; i < 8; i++){ if(i == 4) continue; if(text && i < 5) continue; if(a[i] == rgb){ u2_bind(o, text ? 5 : 0, i, 0); return; } }
}
/* the position knob is white, unless white would vanish: on a ring that is itself light (a1), or on a cover whose main colour (a2) is near white. It goes dark then, blending through the middle. */
static uint32_t knob_ink(uint32_t a1, uint32_t a2){
    float t1 = (2.8f - cr_(a1, 0xffffff)) / 1.4f, t2 = (2.2f - cr_(a2, 0xffffff)) / 1.0f, t = t1 > t2 ? t1 : t2;
    if(t < 0) t = 0; if(t > 1) t = 1; uint32_t v = (uint32_t)lrintf(255.f * (1.f - t)); return v << 16 | v << 8 | v;
}
static void bind_apply(void){
    const uint32_t *a = (const uint32_t *)&g_cur;
    for(int i = 0; i < g_bdn; i++){ bind_t *b = &g_bd[i]; lv_obj_t *o = b->o; lv_color_t c = C(a[b->r1]);
        switch(b->kind){
        case 0: lv_obj_set_style_bg_color(o, c, 0); break;
        case 1: lv_obj_set_style_image_recolor(o, c, 0); break;
        case 2: lv_obj_set_style_bg_color(o, c, 0); lv_obj_set_style_bg_grad_color(o, C(a[b->r2]), 0); break;
        case 3: lv_obj_set_style_arc_color(o, c, LV_PART_MAIN); break;
        case 4: lv_obj_set_style_arc_color(o, c, LV_PART_INDICATOR); break;
        case 5: lv_obj_set_style_text_color(o, c, 0); break;
        case 6: lv_obj_set_style_bg_color(o, C(knob_ink(a[b->r1], a[b->r2])), LV_PART_KNOB); break;
        case 8: for(int h = 0; h < 2; h++){ g_fg[h].stops[0].color = c; g_fg[h].stops[1].color = c; } lv_obj_set_style_bg_color(o, c, 0); lv_obj_invalidate(o); break;
        case 7: for(int h = 0; h < 2; h++){ g_hfg[h].stops[0].color = c; g_hfg[h].stops[1].color = c; } lv_obj_set_style_bg_color(o, c, 0); lv_obj_invalidate(o); break; } }
}
static void menu_relayout(void);
static lv_timer_t *g_cat; static uint32_t g_cat_t;
static void theme_anim(lv_timer_t *t){
    uint32_t now = lv_tick_get(), dt = now - g_cat_t; g_cat_t = now; if(dt > 100) dt = 100;
    float a = 1.f - expf(-(float)dt / 120.f); int done = 1; uint32_t *c = (uint32_t *)&g_cur; const uint32_t *g = (const uint32_t *)&g_goal;
    for(int i = 0; i < 8; i++){ uint32_t v = 0;
        for(int k = 0; k < 3; k++){ float tg = (float)((g[i] >> (16 - 8 * k)) & 255); g_cf[i][k] += (tg - g_cf[i][k]) * a; if(fabsf(tg - g_cf[i][k]) > .6f) done = 0; v = v << 8 | (uint32_t)lrintf(g_cf[i][k]); }
        c[i] = v; }
    if(done){ memcpy(&g_cur, &g_goal, sizeof g_cur); for(int i = 0; i < 8; i++) for(int k = 0; k < 3; k++) g_cf[i][k] = (float)((g[i] >> (16 - 8 * k)) & 255); }
    bind_apply(); menu_relayout();
    if(done){ lv_timer_delete(t); g_cat = NULL; }
}
/* every tick (and when the carousel's centre moves): if the colours the player wants != the colours on screen, set the goal and let them ease there */
void u2_theme_tick(void){
    if(!g_cinit) u2th_init();
    const char *src = theme_g(); int ser = th_ser();   /* the song, and whether its cover's own colours have arrived yet */
    if(src != g_goal_src || (!g_tg && ser != g_goal_ser) || !g_goal_ok){
        int changed = src != g_goal_src || ser != g_goal_ser; if(changed) g_goal_first = lv_tick_get();
        if(!changed && !g_goal_ok && lv_tick_get() - g_goal_t < 200) goto go;   /* its palette is still being read: ask again shortly */
        u2_roles n; int ok = roles_of(src, &n); if(!src) ok = 1;
        if(!ok && lv_tick_get() - g_goal_first > 1500) ok = 1;   /* a song with no cover colours after a moment gets the plain default look (n holds it), never the last song's accent */
        g_goal_t = lv_tick_get(); g_goal_src = src; g_goal_ser = ser;
        if(ok){ g_goal = n; g_goal_ok = 1; } else g_goal_ok = 0;
    }
go:
    if(g_goal_ok && !g_cat && memcmp(&g_cur, &g_goal, sizeof g_cur)){
        g_cat_t = lv_tick_get(); for(int i = 0; i < 8; i++) for(int k = 0; k < 3; k++) g_cf[i][k] = (float)((((uint32_t *)&g_cur)[i] >> (16 - 8 * k)) & 255);
        g_cat = lv_timer_create(theme_anim, 33, NULL); vt_dark(g_cat); }
}
int u2_theme_ready(void){ return g_goal_ok; }
static void u2th_poll(lv_timer_t *t){ (void)t;
    if(g_thwait && g_tov && th_card_has(g_tov_s.id)){ g_thwait = 0; u2_icons_retry(); u2_theme_t c = g_tov_s; th_set(&c); u2_menu_refresh(); }   /* the menu on screen is built again with the pieces; every other screen is built when it opens */
    u2_theme_tick(); }
/* (tests) jump straight to the goal */
void u2_theme_snap(void){ u2_theme_tick(); if(g_goal_ok){ g_cur = g_goal; for(int i = 0; i < 8; i++) for(int k = 0; k < 3; k++) g_cf[i][k] = (float)((((uint32_t *)&g_cur)[i] >> (16 - 8 * k)) & 255); bind_apply(); menu_relayout(); } }
static void root_bg(lv_obj_t *root, uint32_t rgb){
    lv_obj_remove_style_all(root);
    lv_obj_set_size(root, 360, 360); lv_obj_set_pos(root, 0, 0);
    lv_obj_set_style_bg_color(root, C(rgb), 0); lv_obj_set_style_bg_opa(root, LV_OPA_COVER, 0);
    lv_obj_clear_flag(root, LV_OBJ_FLAG_SCROLLABLE);
    if(rgb == g_cur.bg) u2_bind(root, 0, 0, 0);
}
/* "glow bottom": the prototype's radial-gradient(circle at 50% 100%, rgba(main,.30), transparent 62%) on the ground. LVGL 9.2 has no radial gradients, so it is one
 * A8 alpha mask (360x250, built once) recoloured to the cover's main; it sits at the back of the screen and is only drawn where it changes. */
static uint8_t g_fxm[360 * 250]; static lv_image_dsc_t g_fxd; static int g_fxok;
static lv_obj_t *ground_fx_s(lv_obj_t *root, const char *scr){
    const u2_img_t *bd = root ? bd_get(scr) : NULL;
    if(bd && bd->d.header.cf == LV_COLOR_FORMAT_A8 && (!D || D->now < 0)) return NULL;   /* a glow mask shows only while something plays, like the stock glow */
    if(bd){   /* a theme's own background picture replaces the cover glow: scaled to the screen, behind everything */
        lv_obj_t *im = lv_image_create(root); lv_image_set_src(im, &bd->d); lv_image_set_pivot(im, 0, 0); lv_image_set_scale_x(im, 256 * 360 / bd->d.header.w); lv_image_set_scale_y(im, 256 * 360 / bd->d.header.h);
        lv_obj_set_pos(im, 0, 0); lv_obj_remove_flag(im, LV_OBJ_FLAG_CLICKABLE); lv_obj_move_to_index(im, 0);
        if(bd->d.header.cf == LV_COLOR_FORMAT_A8){ lv_obj_set_style_image_recolor(im, C(u2r()->a2), 0); lv_obj_set_style_image_recolor_opa(im, LV_OPA_COVER, 0); u2_bind(im, 1, 7, 0); }   /* a glow mask: white = the cover glow's own colour (a2) over the live ground, exactly as the stock glow */
        return im; }
    if(!root || !D || D->now < 0) return NULL;
    if(!g_fxok){
        for(int y = 0; y < 250; y++) for(int x = 0; x < 360; x++){ float dx = x - 180, dy = y - 250, d = sqrtf(dx * dx + dy * dy), a = d < 249.f ? 77.f * (1.f - d / 249.f) : 0.f; static uint32_t nh = 88172645u; nh ^= nh << 13; nh ^= nh >> 17; nh ^= nh << 5; float nz = ((nh & 0xffff) / 65535.f) - .5f + (((nh >> 16) & 0xffff) / 65535.f) - .5f; a += nz * 1.9f; g_fxm[y * 360 + x] = (uint8_t)(a < 0 ? 0 : a + .5f); }   /* noise before rounding = dither: no bands */
        g_fxd.header.magic = LV_IMAGE_HEADER_MAGIC; g_fxd.header.cf = LV_COLOR_FORMAT_A8; g_fxd.header.w = 360; g_fxd.header.h = 250; g_fxd.header.stride = 360;
        g_fxd.data = g_fxm; g_fxd.data_size = sizeof g_fxm; g_fxok = 1;
    }
    lv_obj_t *im = lv_image_create(root); lv_image_set_src(im, &g_fxd); lv_obj_set_pos(im, 0, 110);
    lv_obj_set_style_image_recolor(im, C(u2r()->a2), 0); lv_obj_set_style_image_recolor_opa(im, LV_OPA_COVER, 0);
    lv_obj_remove_flag(im, LV_OBJ_FLAG_CLICKABLE); lv_obj_move_to_index(im, 0);
    u2_bind(im, 1, 7, 0);
    return im;
}

static void act_np(lv_event_t *e){ (void)e; if(A && A->open_np) A->open_np(); }
static void pulse(lv_obj_t *o, int amt);
/* a tap that leaves the screen shows its pop first (the pop is the answer; ~110 ms) */
typedef struct { void (*fn)(void *); void *ud; } later_t;
static void later_cb(lv_timer_t *t){ later_t *l = lv_timer_get_user_data(t); void (*fn)(void *) = l->fn; void *ud = l->ud; lv_free(l); fn(ud); }
static void later(void (*fn)(void *), void *ud, int ms){ later_t *l = lv_malloc(sizeof *l); l->fn = fn; l->ud = ud; lv_timer_t *t = lv_timer_create(later_cb, ms, l); lv_timer_set_repeat_count(t, 1); }
static void np_go(void *ud){ (void)ud; if(A && A->open_np) A->open_np(); }
static void tap_np(lv_event_t *e){ lv_obj_t *o = lv_event_get_target(e); if(o) pulse(o, 40); later(np_go, NULL, 110); }   /* the island / mini pill: pop, then back to Now Playing */
/* a brief, fading pause / play glyph over the cover whenever the play state flips (pill + icon pop slightly while they fade) */
static lv_obj_t *g_nroot; static int g_pps = -1; static uint32_t g_ppt, g_nchg;   /* g_nchg: when the song last changed */
static void pp_exec(void *o, int32_t v){ lv_obj_set_style_opa(o, v * 255 / 1000, 0); lv_obj_set_style_transform_scale(o, 300 - v * 60 / 1000, 0); }
static void pp_done(lv_anim_t *a){ lv_obj_delete_async((lv_obj_t *)a->var); }
static int g_nhide;   /* (defined with the Now Playing state below) */
static void pp_flash(int playing){
    if(!g_nroot || !g_nhide || (g_pps == playing && lv_tick_get() - g_ppt < 2500) || lv_tick_get() - g_nchg < 2500) return;   /* only on the bare cover: with the controls up, the pause button itself answers */
    g_pps = playing; g_ppt = lv_tick_get();
    lv_obj_t *c = R_(g_nroot, 190, 190, 120, 120, -1, 0x000000, 150); lv_obj_remove_flag(c, LV_OBJ_FLAG_CLICKABLE);
    IC_(c, playing ? "play" : "pause", 50, 25.3f, 25.3f, 0xffffff);
    lv_obj_set_style_transform_pivot_x(c, S(60), 0); lv_obj_set_style_transform_pivot_y(c, S(60), 0);
    lv_anim_t a; lv_anim_init(&a); lv_anim_set_var(&a, c); lv_anim_set_exec_cb(&a, pp_exec); lv_anim_set_values(&a, 1000, 0);
    lv_anim_set_duration(&a, 700); lv_anim_set_path_cb(&a, lv_anim_path_ease_out); lv_anim_set_completed_cb(&a, pp_done); lv_anim_start(&a);
}
static void pulse(lv_obj_t *o, int amt);
static void act_toggle(lv_event_t *e){ (void)e; if(A && A->toggle) A->toggle(); }   /* the icon swap (u2_now_refresh) pops the button; the big flash is for the art-only view */
static void btn_pop(lv_event_t *e){   /* a transport button pops (the circle and its icon, the icon a touch more) like the speed-dial dots */
    lv_obj_t *b = lv_event_get_target(e); if(!b) return; pulse(b, 40);
    lv_obj_t *par = lv_obj_get_parent(b); int ix = (int)lv_obj_get_index(b); if(par && ix + 1 < (int)lv_obj_get_child_count(par)){ lv_obj_t *ic = lv_obj_get_child(par, ix + 1); if(ic && lv_obj_check_type(ic, &lv_image_class)) pulse(ic, 80); }
}
static void act_prev(lv_event_t *e){ btn_pop(e); if(A && A->prev) A->prev(); }
static void act_next(lv_event_t *e){ btn_pop(e); if(A && A->next) A->next(); }

/* ---- status chrome ------------------------------------------------------------------------------------------- */
static void clock_str(char *o, int n){ snprintf(o, n, "%d:%02d", D->hour % 12 ? D->hour % 12 : 12, D->min); }
/* ONE clock: every time label on every screen (the island, the menu's status row, Now Playing, the lock screen) registers here and one 1 s timer rewrites them all
 * whenever the minute changes, so two screens can never show different times. Screens only create their label; none of them keeps its own copy of the time. */
#define CLK_MAX 12
static lv_obj_t *g_clk[CLK_MAX]; static int g_clk_min = -1;
static void clk_del(lv_event_t *e){ lv_obj_t *o = lv_event_get_target(e); for(int i = 0; i < CLK_MAX; i++) if(g_clk[i] == o) g_clk[i] = NULL; }
static void clk_sync(lv_timer_t *t){
    (void)t; if(!D) return; int m = D->hour * 60 + D->min; if(m == g_clk_min) return; g_clk_min = m;
    char s[16]; clock_str(s, sizeof s);
    for(int i = 0; i < CLK_MAX; i++) if(g_clk[i]) lv_label_set_text(g_clk[i], s);
}
void u2_clock_refresh(void){ clk_sync(NULL); }   /* the adapter calls this when it has moved DATA's clock on */
static lv_obj_t *clk_reg(lv_obj_t *l){
    if(!l) return l;
    for(int i = 0; i < CLK_MAX; i++) if(!g_clk[i]){ g_clk[i] = l; lv_obj_add_event_cb(l, clk_del, LV_EVENT_DELETE, NULL); break; }
    if(D) g_clk_min = D->hour * 60 + D->min;   /* the label was just made with the current time */
    return l;
}
/* the island: a 44px band along the rim (r212) carrying [np][clock][battery], each turned to follow the curve */
static lv_obj_t *rot_item(lv_obj_t *p, float ct, float w, float h){
    float cx = 250 + 212 * sinf(ct * 3.14159265f / 180), cy = 250 - 212 * cosf(ct * 3.14159265f / 180);
    lv_obj_t *o = R_(p, cx - w / 2, cy - h / 2, w, h, 0, 0, LV_OPA_TRANSP);
    /* no transform: a rotated layer is clipped / dropped by the device's small draw-layer budget, so the items sit on the curve upright */
    return o;
}
/* "Now Playing" glyph: a beamed pair of notes drawn from shapes (so it is exactly centred and crisp at any colour) in a 24 x 23 css box at (x, y) */
/* the battery: a pill whose fill is the charge. The number (and the charging bolt) is drawn twice, dark on the fill and light off it, each copy
 * clipped by its own container, so it reads at any level. The tip is part of the body and fills too at 100. Low (<= 20) turns red, charging green. */
static lv_obj_t *g_bats[8]; static int g_bat_pct[8], g_bat_chg[8]; static float g_bat_cv[8];   /* g_bat_cv: 0 = a straight pill; else the angle (deg from the top) it sits at on the island band */
/* a line keeps a POINTER to its points, so they must live as long as the line does: a shared ring of 32 slots was overwritten by later batteries and bolts, which
 * bent or erased the tip of a battery that was still on screen. Each line now owns its points and frees them when it is deleted. */
static void lpts_free(lv_event_t *e){ lv_free(lv_event_get_user_data(e)); }
static lv_point_precise_t *lpts_own(lv_obj_t *l, int n){ lv_point_precise_t *q = lv_malloc(sizeof(lv_point_precise_t) * n); lv_obj_add_event_cb(l, lpts_free, LV_EVENT_DELETE, q); return q; }
static void bat_bolt(lv_obj_t *p, float x, float y, uint32_t rgb){
    lv_obj_t *l = lv_line_create(p); lv_point_precise_t *q = lpts_own(l, 4);
    q[0] = (lv_point_precise_t){ S(6.5f), S(0) }; q[1] = (lv_point_precise_t){ S(1), S(7) }; q[2] = (lv_point_precise_t){ S(6), S(7) }; q[3] = (lv_point_precise_t){ S(2.5f), S(14) };
    lv_obj_remove_flag(l, LV_OBJ_FLAG_CLICKABLE); lv_obj_set_pos(l, S(x), S(y)); lv_line_set_points(l, q, 4);
    lv_obj_set_style_line_width(l, S(2.6f), 0); lv_obj_set_style_line_color(l, C(rgb), 0); lv_obj_set_style_line_rounded(l, true, 0);
}
/* ---- the battery picture: a CUTOUT ----------------------------------------------------------------------------------------------
 * One flat picture, 36 x 16 px (battery_36.u2i), read pixel by pixel with the cutout rule the whole theme system uses:
 *   transparent   nothing is drawn
 *   magenta       an AREA THE CODE FILLS: here the charge, left to right, in the charge colour (the rest in the empty colour); a darker magenta darkens the fill (shading)
 *   any colour    shown exactly as drawn (outline, shine, a logo, a face; white, grey and black are ordinary colours)
 * Without a theme's picture the stock cutout below is used,
 * so there is one code path. The player bakes it per charge level; on the curved island the same picture is bent along the band, sampled per pixel. */
#define BM_W U2W_BATTERY
#define BM_H U2H_BATTERY
static uint32_t g_bstock[BM_W * BM_H]; static int g_bstock_ok;
typedef struct { const uint32_t *px; int w, h, st; float x0, x1; } bmask_t;
static float bcov(float x, float y, float x0, float x1, float y0, float y1){   /* coverage of the pixel centred (x, y) by the rectangle [x0,x1] x [y0,y1] */
    float cx = fminf(x + .5f, x1) - fmaxf(x - .5f, x0), cy = fminf(y + .5f, y1) - fmaxf(y - .5f, y0); return (cx > 0 && cy > 0) ? cx * cy : 0; }
static int bm_mono(uint32_t v, float *lum){   /* 1 = a fill-key (magenta) pixel: an area the code fills; *lum = its shading */
    float l; float k = u2_cut_key((v >> 16) & 255, (v >> 8) & 255, v & 255, &l); if(lum) *lum = l; return k > .5f;
}
static void bmask_get(bmask_t *m){
    const lv_image_dsc_t *d = u2_sprite("battery", BM_W);
    if(d && d->header.cf == LV_COLOR_FORMAT_ARGB8888 && d->data){ m->px = (const uint32_t *)d->data; m->w = d->header.w; m->h = d->header.h; m->st = d->header.stride / 4; }
    else {
        if(!g_bstock_ok){ g_bstock_ok = 1;   /* the stock cutout: a body and a nub, sharp-cornered, to the proportions of the one Al drew (body 905 x 418, nub 87 x 207 of 992 x 418) */
            const float bw = 32.84f, bh = 15.17f, nw = 3.16f, nh = 7.51f, oy = (BM_H - bh) / 2;
            for(int y = 0; y < BM_H; y++) for(int x = 0; x < BM_W; x++){
                float a = bcov((float)x + .5f, (float)y + .5f, 0, bw, oy, oy + bh) + bcov((float)x + .5f, (float)y + .5f, bw, bw + nw, oy + (bh - nh) / 2, oy + (bh + nh) / 2);
                g_bstock[y * BM_W + x] = ((uint32_t)(255.f * (a > 1 ? 1 : a) + .5f) << 24) | 0xff00ff; } }
        m->px = g_bstock; m->w = BM_W; m->h = BM_H; m->st = BM_W;
    }
    m->x0 = (float)m->w; m->x1 = -1;   /* how far the fillable area reaches: the charge boundary is measured across it */
    for(int y = 0; y < m->h; y++) for(int x = 0; x < m->w; x++){ uint32_t v = m->px[y * m->st + x]; float l; if((v >> 24) > 127 && bm_mono(v, &l) && l > .5f){ if(x < m->x0) m->x0 = (float)x; if(x + 1 > m->x1) m->x1 = (float)(x + 1); } }
    if(m->x1 < 0){ m->x0 = 0; m->x1 = (float)m->w; }
}
static void bm_sample(const bmask_t *m, float fx, float fy, float *A, float *rgb){   /* bilinear, alpha-weighted colour; 0 outside the picture */
    float xs = fx - .5f, ys = fy - .5f; int x0 = (int)floorf(xs), y0 = (int)floorf(ys); float tx = xs - x0, ty = ys - y0, a = 0, c[3] = { 0, 0, 0 };
    for(int j = 0; j < 2; j++) for(int i = 0; i < 2; i++){ int x = x0 + i, y = y0 + j; if(x < 0 || y < 0 || x >= m->w || y >= m->h) continue;
        float w = (i ? tx : 1 - tx) * (j ? ty : 1 - ty); uint32_t v = m->px[y * m->st + x]; float al = (v >> 24) / 255.f;
        a += w * al; c[0] += w * al * ((v >> 16) & 255); c[1] += w * al * ((v >> 8) & 255); c[2] += w * al * (v & 255); }
    *A = a; for(int k = 0; k < 3; k++) rgb[k] = a > 0 ? c[k] / a : 0;
}
static void tip_free(lv_event_t *e){ lv_draw_buf_destroy(lv_event_get_user_data(e)); }
/* bakes the battery at `pct` into a picture on `box`; curved: bent along the island band at `ang` (box = the 500 x 500 css screen), else laid flat at the box's corner.
 * Returns how far the charge reaches, in css px from the pill's near end (the number's dark copy is clipped to it). */
static float bat_bake(lv_obj_t *box, int pct, uint32_t hi, int curved, float ang, float R, float th_s){
    const uint32_t TRK = 0x44454f; const float k = 0.72f, D2R = 3.14159265f / 180.f, R2D = 180.f / 3.14159265f, LC = 49.f, HC = 24.f;   /* the pill's length and height in css px: the mask is stretched over it */
    bmask_t m; bmask_get(&m);
    float frac = pct >= 100 ? 1.f : fmaxf(.03f, pct / 100.f), xb = m.x0 + frac * (m.x1 - m.x0);
    int BW = curved ? 60 : m.w, BH = curved ? 44 : m.h, ox = 0, oy = 0;
    if(curved){ float cx = k * (250 + R * sinf(ang * D2R)), cy = k * (250 - R * cosf(ang * D2R)); ox = (int)floorf(cx) - BW / 2; oy = (int)floorf(cy) - BH / 2; }
    lv_draw_buf_t *tb = lv_draw_buf_create(BW, BH, LV_COLOR_FORMAT_ARGB8888, 0);
    if(tb){
        lv_color_t ce = C(TRK), ch = C(hi);
        for(int y = 0; y < BH; y++){ uint8_t *row = (uint8_t *)tb->data + (size_t)y * tb->header.stride;
            for(int x = 0; x < BW; x++){
                float fx, fy, A, sc[3];
                if(curved){ float Xc = (ox + x + .5f) / k, Yc = (oy + y + .5f) / k, dx = Xc - 250, dy = 250 - Yc, r = sqrtf(dx * dx + dy * dy), th = atan2f(dx, dy) * R2D;
                    fx = (th - th_s) * D2R * R * m.w / LC; fy = ((R + HC / 2) - r) * m.h / HC; }
                else { fx = x + .5f; fy = y + .5f; }
                bm_sample(&m, fx, fy, &A, sc);
                float f = xb - fx + .5f; f = f < 0 ? 0 : f > 1 ? 1 : f;
                float sr = ce.red + (ch.red - ce.red) * f, sg = ce.green + (ch.green - ce.green) * f, sb = ce.blue + (ch.blue - ce.blue) * f;   /* the fill here: charge or empty */
                { float l, k = u2_cut_key((int)(sc[0] + .5f), (int)(sc[1] + .5f), (int)(sc[2] + .5f), &l);   /* how far this is the fill key (magenta); the rest is a colour to keep */
                  sr = sr * l * k + sc[0] * (1 - k); sg = sg * l * k + sc[1] * (1 - k); sb = sb * l * k + sc[2] * (1 - k); }
                row[x * 4 + 0] = (uint8_t)(sb + .5f); row[x * 4 + 1] = (uint8_t)(sg + .5f); row[x * 4 + 2] = (uint8_t)(sr + .5f); row[x * 4 + 3] = (uint8_t)(A * 255.f + .5f); } }
        lv_draw_buf_invalidate_cache(tb, NULL);
        lv_obj_t *im = lv_image_create(box); lv_image_set_src(im, tb); lv_obj_remove_flag(im, LV_OBJ_FLAG_CLICKABLE); lv_obj_set_pos(im, ox, oy);
        lv_obj_add_event_cb(im, tip_free, LV_EVENT_DELETE, tb);
    }
    return pct >= 100 ? LC : (xb - 0) * LC / m.w;
}
/* Battery saver: on at 20% and below (off again at 25% or on the charger). While it is on, everything that wakes the radio or runs an animation for looks stays off (artist photos and
 * online lyrics are not fetched, the island's cover stops turning) and the battery's fill is yellow. */
int u2_saver(void){
    static int on; int p = D ? D->batt : -1; int mode = cfg_get_int("ui2_saver", 1);   /* 0 off, 1 auto (at 20% and below), 2 always on */
    if(!D || p < 0 || D->charging) on = 0; else if(p <= 20) on = 1; else if(p >= 25) on = 0;
    return mode == 2 ? 1 : mode == 0 ? 0 : on;
}
static uint32_t bat_hi(int pct, int chg){ int unk = pct < 0; return chg ? 0x5fd47a : (pct <= 10 && !unk) ? 0xff5a4f : u2_saver() ? 0xffd60a : K_LIGHT; }
static void bat_build(lv_obj_t *box, int pct, int chg){
    const float w = 46, h = 24;
    int unk = pct < 0; if(pct < 0) pct = 0; if(pct > 100) pct = 100;
    uint32_t hi = bat_hi(pct, chg); (void)unk;
    char s[8]; snprintf(s, sizeof s, unk ? "--" : "%d", pct);
    const lv_font_t *fn = FN(17, 600);
    float tw = lv_text_get_width(s, strlen(s), fn, 0) / 0.72f + 1, bw = chg ? 7 : 0, gap = chg ? 2 : 0, x0 = (w - (bw + gap + tw)) / 2, tx = x0 + bw + gap, by = (h - 14) / 2;
    float f = bat_bake(box, pct, hi, 0, 0, 0, 0);   /* the battery picture: a theme's mask or the stock one */
    T_(box, s, 17, 600, hi, LV_OPA_COVER, tx, 0, tw + 6, h, LV_TEXT_ALIGN_LEFT); if(chg) bat_bolt(box, x0, by, hi);
    lv_obj_t *fl = R_(box, 0, 0, f, h, 0, 0, LV_OPA_TRANSP);   /* the dark copy of the number shows only where the charge is */
    T_(fl, s, 17, 600, K_INK, LV_OPA_COVER, tx, 0, tw + 6, h, LV_TEXT_ALIGN_LEFT); if(chg) bat_bolt(fl, x0, by, K_INK);
}

/* ---- the battery's number, set along the pill's tilt ----------------------------------------------------------------------------
 * A rotated label needs a transform layer, which the device cannot afford, so the tilt is baked: the number (and the charging bolt) is drawn once at twice the size
 * into a scratch canvas, rotated and averaged down into a small A8 mask (an ordinary image: no layer, no per-frame cost), and a soft drop shadow is derived from the mask.
 * Rebuilt only when the charge changes. */
static void btx_del(lv_event_t *e){ lv_draw_buf_t *b = lv_event_get_user_data(e); if(b) lv_draw_buf_destroy(b); }
static float btx_seg(float px, float py, float ax, float ay, float bx, float by){
    float dx = bx - ax, dy = by - ay, t = ((px - ax) * dx + (py - ay) * dy) / (dx * dx + dy * dy); t = t < 0 ? 0 : t > 1 ? 1 : t;
    float qx = ax + t * dx - px, qy = ay + t * dy - py; return sqrtf(qx * qx + qy * qy);
}
static float btx_samp(const uint8_t *a, int w, int h, float x, float y){   /* bilinear alpha at a source position (0 outside) */
    x -= .5f; y -= .5f; int x0 = (int)floorf(x), y0 = (int)floorf(y); float fx = x - x0, fy = y - y0, v = 0;
    for(int j = 0; j < 2; j++) for(int i = 0; i < 2; i++){
        int xx = x0 + i, yy = y0 + j; float k = (i ? fx : 1 - fx) * (j ? fy : 1 - fy);
        if(xx >= 0 && xx < w && yy >= 0 && yy < h) v += k * a[yy * w + xx];
    }
    return v;
}
/* the mask and its shadow, or NULL; *ow, *oh = their size in panel px */
static lv_draw_buf_t *btx_bake(const char *s, int chg, float deg, lv_draw_buf_t **shadow, int *ow, int *oh){
    const lv_font_t *f = FN(34, 600);   /* the 24 px face: twice the size of the 12 px one that is shown */
    int tw = lv_text_get_width(s, strlen(s), f, 0), lh = f->line_height, bw = chg ? 12 : 0, gp = chg ? 8 : 0, w1 = tw + bw + gp + 8, h1 = lh + 8;
    lv_draw_buf_t *d = lv_draw_buf_create(w1, h1, LV_COLOR_FORMAT_ARGB8888, 0); if(!d) return NULL;
    lv_obj_t *cv = lv_canvas_create(lv_layer_top()); lv_canvas_set_draw_buf(cv, d); lv_canvas_fill_bg(cv, C(0x000000), LV_OPA_TRANSP);
    lv_layer_t ly; lv_canvas_init_layer(cv, &ly);
    lv_draw_label_dsc_t ld; lv_draw_label_dsc_init(&ld); ld.font = f; ld.color = C(0xffffff); ld.text = s;
    lv_area_t ar = { 4 + bw + gp, 4, 4 + bw + gp + tw + 2, 4 + lh - 1 }; lv_draw_label(&ly, &ld, &ar);
    lv_canvas_finish_layer(cv, &ly); lv_obj_delete(cv);
    uint8_t *a = malloc((size_t)w1 * h1); if(!a){ lv_draw_buf_destroy(d); return NULL; }
    for(int y = 0; y < h1; y++){ const uint8_t *row = (const uint8_t *)d->data + (size_t)y * d->header.stride; for(int x = 0; x < w1; x++) a[y * w1 + x] = row[x * 4 + 3]; }
    lv_draw_buf_destroy(d);
    if(chg){   /* the bolt: a rounded 3-segment stroke, 1.44 source px per css px */
        const float k = 1.44f, bx = 4, by = 4 + (lh - 14 * k) / 2, P[4][2] = { { 6.5f, 0 }, { 1, 7 }, { 6, 7 }, { 2.5f, 14 } }, hw = 1.3f * k;
        for(int y = 0; y < h1; y++) for(int x = 0; x < bw + 4 + 4 && x < w1; x++){
            float px = x + .5f, py = y + .5f, dm = 1e9f;
            for(int i = 0; i < 3; i++){ float dd = btx_seg(px, py, bx + P[i][0] * k, by + P[i][1] * k, bx + P[i + 1][0] * k, by + P[i + 1][1] * k); if(dd < dm) dm = dd; }
            float cov = hw + .5f - dm; cov = cov < 0 ? 0 : cov > 1 ? 1 : cov;
            int v = (int)(cov * 255); if(v > a[y * w1 + x]) a[y * w1 + x] = (uint8_t)v;
        }
    }
    float r = deg * 3.14159265f / 180.f, c = cosf(r), sn = sinf(r);
    int W = (int)ceilf((w1 * fabsf(c) + h1 * fabsf(sn)) / 2) + 4, H = (int)ceilf((w1 * fabsf(sn) + h1 * fabsf(c)) / 2) + 4;
    lv_draw_buf_t *m = lv_draw_buf_create(W, H, LV_COLOR_FORMAT_A8, 0), *sh = lv_draw_buf_create(W, H, LV_COLOR_FORMAT_A8, 0);
    uint8_t *t1 = malloc((size_t)W * H), *t2 = malloc((size_t)W * H);
    if(!m || !sh || !t1 || !t2){ free(a); free(t1); free(t2); if(m) lv_draw_buf_destroy(m); if(sh) lv_draw_buf_destroy(sh); return NULL; }
    for(int y = 0; y < H; y++) for(int x = 0; x < W; x++){
        float u = x + .5f - W / 2.f, v = y + .5f - H / 2.f, acc = 0;
        for(int j = 0; j < 2; j++) for(int i = 0; i < 2; i++){
            float uu = u + (i ? .25f : -.25f), vv = v + (j ? .25f : -.25f);
            acc += btx_samp(a, w1, h1, (uu * c + vv * sn) * 2 + w1 / 2.f, (-uu * sn + vv * c) * 2 + h1 / 2.f);   /* inverse of a clockwise turn */
        }
        t1[y * W + x] = (uint8_t)(acc / 4 + .5f);
    }
    for(int y = 0; y < H; y++){ uint8_t *o = (uint8_t *)m->data + (size_t)y * m->header.stride; for(int x = 0; x < W; x++) o[x] = t1[y * W + x]; }
    for(int pass = 0; pass < 2; pass++){   /* the shadow: two box blurs of the mask, then dropped one px */
        for(int y = 0; y < H; y++) for(int x = 0; x < W; x++){ int sum = 0, n = 0;
            for(int j = -1; j <= 1; j++) for(int i = -1; i <= 1; i++){ int xx = x + i, yy = y + j; if(xx >= 0 && xx < W && yy >= 0 && yy < H){ sum += t1[yy * W + xx]; n++; } }
            t2[y * W + x] = (uint8_t)(sum / n); }
        memcpy(t1, t2, (size_t)W * H);
    }
    for(int y = 0; y < H; y++){ uint8_t *o = (uint8_t *)sh->data + (size_t)y * sh->header.stride; for(int x = 0; x < W; x++){ int yy = y - 1; int v = yy >= 0 ? (int)(t1[yy * W + x] * 2.2f) : 0; o[x] = (uint8_t)(v > 255 ? 255 : v); } }
    free(a); free(t1); free(t2); *shadow = sh; *ow = W; *oh = H; return m;
}
/* the number, tilted `deg`, centred on css (cx, cy), inside `p` whose own origin is at css (px0, py0); shadow_opa 0 = none */
static void btx_put(lv_obj_t *p, const char *s, int chg, float deg, float cx, float cy, float px0, float py0, uint32_t col, int shadow_opa){
    lv_draw_buf_t *sh = NULL; int w = 0, h = 0; lv_draw_buf_t *m = btx_bake(s, chg, deg, &sh, &w, &h); if(!m) return;
    int x = S(cx) - S(px0) - w / 2, y = S(cy) - S(py0) - h / 2;
    if(shadow_opa > 0){
        lv_obj_t *si = lv_image_create(p); lv_image_set_src(si, sh); lv_obj_set_pos(si, x, y); lv_obj_remove_flag(si, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_image_recolor(si, C(0x000000), 0); lv_obj_set_style_image_recolor_opa(si, LV_OPA_COVER, 0); lv_obj_set_style_image_opa(si, (lv_opa_t)shadow_opa, 0);
        lv_obj_add_event_cb(si, btx_del, LV_EVENT_DELETE, sh);
    } else lv_draw_buf_destroy(sh);
    lv_obj_t *ti = lv_image_create(p); lv_image_set_src(ti, m); lv_obj_set_pos(ti, x, y); lv_obj_remove_flag(ti, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_image_recolor(ti, C(col), 0); lv_obj_set_style_image_recolor_opa(ti, LV_OPA_COVER, 0);
    lv_obj_add_event_cb(ti, btx_del, LV_EVENT_DELETE, m);
}

/* a band-following arc: radius r (centre line), width wd, angles in the island's frame (deg clockwise from the top). No transforms: LVGL strokes arcs natively, so the
 * battery bends with the curved island and costs no draw layer. */
/* the battery bent along the island band at `ang`: the same pill (46 x 24, tip, number, fill, bolt) as bat_build, drawn from arcs. The box is the whole 500 x 500 css screen. */
static void bat_build_curve(lv_obj_t *box, int pct, int chg, float ang){
    const float R = 212, w = 46, h = 24, rc = h / 2; const float D2R = 3.14159265f / 180.f, R2D = 180.f / 3.14159265f;
    int unk = pct < 0; if(pct < 0) pct = 0; if(pct > 100) pct = 100;
    uint32_t hi = bat_hi(pct, chg); (void)unk;
    float span = w / R * R2D, th_s = ang - span / 2;   /* the pill's near end, as an angle */
    float px = 250 + R * sinf(ang * D2R), py = 250 - R * cosf(ang * D2R);                              /* the pill's centre on the band */
    float Lf = bat_bake(box, pct, hi, 1, ang, R, th_s), th_e = th_s + Lf / R * R2D;                    /* the battery picture, bent along the band; Lf = how far the charge reaches */
    char s[8]; snprintf(s, sizeof s, unk ? "--" : "%d", pct);
    btx_put(box, s, chg, ang, px, py, 0, 0, hi, 0);                                                   /* the number, tilted with the pill, with a soft drop shadow */
    float wx = 250 + R * sinf(th_s * D2R) - rc, wr = 250 + R * sinf(th_e * D2R);                        /* the dark number is clipped to the fill */
    lv_obj_t *fl = R_(box, wx, py - 20, wr - wx, 40, 0, 0, LV_OPA_TRANSP);
    btx_put(fl, s, chg, ang, px, py, wx, py - 20, K_INK, 0);                                           /* the same number in ink, shown only where the fill is */
}
static void bat_gone(lv_event_t *e){ for(int i = 0; i < 8; i++) if(g_bats[i] == lv_event_get_target_obj(e)) g_bats[i] = NULL; }   /* a deleted battery leaves its slot at once (a stale pointer can land on a new widget, which then grew a battery) */
static lv_obj_t *bat_make(lv_obj_t *p, float x, float y){
    lv_obj_t *b = R_(p, x, y, 50, 24, 0, 0, LV_OPA_TRANSP); int i = 0;
    for(; i < 8; i++) if(!g_bats[i] || !lv_obj_is_valid(g_bats[i])) break;
    if(i == 8) i = 7;
    g_bats[i] = b; lv_obj_add_event_cb(b, bat_gone, LV_EVENT_DELETE, NULL); g_bat_cv[i] = 0; g_bat_pct[i] = D ? D->batt : 0; g_bat_chg[i] = D ? D->charging : 0; bat_build(b, g_bat_pct[i], g_bat_chg[i]); return b;
}
static lv_obj_t *bat_make_curve(lv_obj_t *p, float ang, float at){   /* tilted `ang`, its centre sitting where the band is at `at` degrees */
    const float Rb = 212, D2R = 3.14159265f / 180.f;
    lv_obj_t *b = R_(p, Rb * (sinf(at * D2R) - sinf(ang * D2R)), Rb * (cosf(ang * D2R) - cosf(at * D2R)), 500, 500, 0, 0, LV_OPA_TRANSP); lv_obj_remove_flag(b, LV_OBJ_FLAG_CLICKABLE); int i = 0;
    for(; i < 8; i++) if(!g_bats[i] || !lv_obj_is_valid(g_bats[i])) break;
    if(i == 8) i = 0;
    g_bats[i] = b; lv_obj_add_event_cb(b, bat_gone, LV_EVENT_DELETE, NULL); g_bat_cv[i] = ang; g_bat_pct[i] = D ? D->batt : 0; g_bat_chg[i] = D ? D->charging : 0; bat_build_curve(b, g_bat_pct[i], g_bat_chg[i], ang); return b;
}
static void bat_sync(void){
    if(!D) return;
    for(int i = 0; i < 8; i++) if(g_bats[i] && lv_obj_is_valid(g_bats[i]) && (g_bat_pct[i] != D->batt || g_bat_chg[i] != D->charging)){
        g_bat_pct[i] = D->batt; g_bat_chg[i] = D->charging; lv_obj_clean(g_bats[i]); if(g_bat_cv[i] != 0) bat_build_curve(g_bats[i], D->batt, D->charging, g_bat_cv[i]); else bat_build(g_bats[i], D->batt, D->charging); }
}
/* every live mini player / island np (the menu, Music, Genres... each have their own): all of them follow the playing song, not just the last one built */
typedef struct { lv_obj_t *p, *art, *tt; } chrome_t;
static chrome_t g_minis[8], g_isls[8];
static void chrome_drop(chrome_t *a, lv_obj_t *p){ for(int i = 0; i < 8; i++) if(a[i].p == p) a[i] = (chrome_t){ 0 }; }
static chrome_t *chrome_add(chrome_t *a, lv_obj_t *p){
    for(int i = 0; i < 8; i++) if(a[i].p && !lv_obj_is_valid(a[i].p)) a[i] = (chrome_t){ 0 };
    for(int i = 0; i < 8; i++) if(!a[i].p){ a[i] = (chrome_t){ p, NULL, NULL }; return &a[i]; }
    a[0] = (chrome_t){ p, NULL, NULL }; return &a[0];
}
static void inp_gone(lv_event_t *e){ chrome_drop(g_isls, lv_event_get_target(e)); }
/* the top island's cover turns slowly while a song plays (a turn in 40 s); it keeps its angle across rebuilds and the Now Playing pill below does not turn */
extern int ui_screen_backlight_on(void);
static float g_isl_ang; static uint32_t g_isl_last; static lv_timer_t *g_isl_tm;
static void isl_apply(lv_obj_t *a){ if(!a) return; lv_image_set_pivot(a, S(26), S(26)); lv_image_set_rotation(a, ((int)(g_isl_ang * 10.f) % 3600 + 3600) % 3600); }
static void isl_tick(lv_timer_t *t){
    (void)t; uint32_t now = lv_tick_get(), dt = now - g_isl_last; g_isl_last = now; if(dt > 400) dt = 400;
    if(!D || !D->playing || !ui_screen_backlight_on()) return;
    int any = 0; for(int i = 0; i < 8; i++) if(g_isls[i].p && lv_obj_is_valid(g_isls[i].p) && g_isls[i].art){ any = 1; break; }
    if(!any) return;
    if(!u2_saver()) g_isl_ang += dt * 0.009f; if(g_isl_ang >= 360.f) g_isl_ang -= 360.f;
    for(int i = 0; i < 8; i++) if(g_isls[i].p && lv_obj_is_valid(g_isls[i].p) && g_isls[i].art) isl_apply(g_isls[i].art);
}
static void isl_start(void){ if(!g_isl_tm){ g_isl_last = lv_tick_get(); g_isl_tm = lv_timer_create(isl_tick, 100, NULL); vt_dark(g_isl_tm); } }
static int g_isl_menu;   /* set while the menu builds its island: a long press on the band is the Debug Mode entry there */
static void isl_lp(lv_event_t *e){ if(lv_event_get_user_data(e) && A && A->debug) A->debug(); }
void u2_chrome_sync(void);
/* The panel went dark / came back (called from main.c's draw_set_dark, the one place the display is switched). While dark nothing is drawn, so ui2's
 * own VISUAL timers stop (the cover spin, the colour poll and fade, the touch watch): fewer wakeups, less CPU, and no queue or playback logic is in this
 * list (those keep running). On wake they resume and the clock, battery and island are brought up to date before the first repaint. */
void u2_dark(int dark){
    g_dark = dark; vt_dark(g_isl_tm); vt_dark(g_ms_tm); vt_dark(g_th_tm); vt_dark(g_cat);
    if(!dark){ g_isl_last = lv_tick_get(); u2_chrome_sync(); }
}
/* The image lock screen's only text: "Swipe down to unlock", small, at half strength, drawn with an inverting blend so it reads on any picture (as a crosshair does),
 * with a soft drop shadow beneath for the mid-greys where an inversion would vanish. Both are baked A8 masks (ui2_icons.c); the invert is one small layer. */
static lv_obj_t *g_hint_t, *g_hint_s; static int g_hint_y, g_hint_dy, g_hint_k;   /* g_hint_k: 0 hidden .. 255 shown */
static void hint_gone(lv_event_t *e){ lv_obj_t *o = lv_event_get_target(e); if(o == g_hint_t) g_hint_t = NULL; if(o == g_hint_s) g_hint_s = NULL; }
static void hint_apply(void){   /* position from the drag; strength = shown-ness x a little fade as it rises */
    lv_opa_t o = (lv_opa_t)((255 + g_hint_dy * 100 / 160) * g_hint_k / 255);
    if(g_hint_s){ lv_obj_set_y(g_hint_s, g_hint_y + 1 + g_hint_dy); lv_obj_set_style_opa(g_hint_s, o, 0); }
    if(g_hint_t){ lv_obj_set_y(g_hint_t, g_hint_y + g_hint_dy); lv_obj_set_style_opa(g_hint_t, o, 0); }
}
static void hint_k_cb(void *v, int32_t k){ (void)v; g_hint_k = k; hint_apply(); }
/* the hint is hidden until the lock screen is tapped (or swiped); then it fades in and stays */
void u2_lock_hint_show(void){
    if(g_hint_k > 0 || (!g_hint_t && !g_hint_s)) return;
    lv_anim_t an; lv_anim_init(&an); lv_anim_set_var(&an, &g_hint_k); lv_anim_set_exec_cb(&an, hint_k_cb); lv_anim_set_values(&an, 0, 255); lv_anim_set_duration(&an, 220); lv_anim_start(&an);
}
/* the hint rides a finger swiping up (dy < 0 = up); 0 puts it back */
void u2_lock_hint_drag(int dy){
    if(dy > 0) dy = 0; if(dy < -160) dy = -160;
    if(dy < -4) u2_lock_hint_show();
    if(dy <= -110) u2_hint_mark(H_LOCK);
    g_hint_dy = dy; hint_apply();
}
lv_obj_t *u2_lock_hint(lv_obj_t *p){
    const int W = 164, H = 30, X = (360 - W) / 2, Y = 300;
    g_hint_s = NULL; g_hint_t = NULL; g_hint_y = Y; g_hint_dy = 0; g_hint_k = 0; lv_anim_delete(&g_hint_k, hint_k_cb);
    const lv_image_dsc_t *cs = u2_sprite("lockhint", W);   /* a theme's own picture of the hint (164x30): shown as drawn, in any language the artist chose */
    if(cs){
        lv_obj_t *im = lv_image_create(p); lv_image_set_src(im, cs); skin_place(im, "lockhint", W, X, Y, 1, 1, NULL); lv_obj_remove_flag(im, LV_OBJ_FLAG_CLICKABLE);
        g_hint_t = im; g_hint_y = lv_obj_get_y(im); lv_obj_add_event_cb(im, hint_gone, LV_EVENT_DELETE, NULL); hint_apply(); hint_arm(H_LOCK, im, HK_LOCK, 24); return im;
    }
    /* stock: the words in the current language, white over a one-pixel black shadow, in the interface font (so every language is covered) */
    const char *txt = tr("Swipe up to unlock"); const lv_font_t *f = FN(15, 500);
    lv_obj_t *sh = NULL, *t = NULL;
    for(int k = 0; k < 2; k++){
        lv_obj_t *l = lv_label_create(p); lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
        lv_obj_set_style_text_font(l, f, 0); lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_text_color(l, k ? C(0xFFFFFF) : C(0x000000), 0); lv_obj_set_style_text_opa(l, k ? 230 : 150, 0);
        lv_label_set_text(l, txt); lv_obj_set_size(l, W + 40, f->line_height); lv_obj_set_pos(l, X - 20 + (k ? 0 : 1), Y + (H - f->line_height) / 2 + (k ? 0 : 1));
        lv_obj_remove_flag(l, LV_OBJ_FLAG_CLICKABLE); lv_obj_add_event_cb(l, hint_gone, LV_EVENT_DELETE, NULL);
        if(k) t = l; else sh = l;
    }
    g_hint_s = sh; g_hint_t = t; g_hint_y = Y + (H - f->line_height) / 2; hint_apply(); hint_arm(H_LOCK, t, HK_LOCK, 24);
    return t;
}

static lv_obj_t *g_isl_kid[16]; static int g_isl_nk;   /* everything the island is made of (the Songs ring moves it out of the way) */
lv_obj_t *u2_island(lv_obj_t *parent, int with_np){
    int kid0 = (int)lv_obj_get_child_count(parent);
    lv_obj_t *arc = lv_arc_create(parent); lv_obj_remove_style_all(arc);
    lv_obj_set_size(arc, S(468), S(468)); lv_obj_set_pos(arc, S(250) - S(468) / 2, S(250) - S(468) / 2);   /* LVGL strokes inward from size/2: outer r234 + width 44 = the band centred on r212 */
    lv_arc_set_rotation(arc, 0); lv_arc_set_bg_angles(arc, 251, 289); lv_arc_set_range(arc, 0, 1); lv_arc_set_value(arc, 0);
    lv_obj_set_style_arc_width(arc, S(44), LV_PART_MAIN); lv_obj_set_style_arc_color(arc, C(0x040405), LV_PART_MAIN);
    lv_obj_set_style_arc_opa(arc, 250, LV_PART_MAIN);   /* near the Now Playing pill's black */ lv_obj_set_style_arc_rounded(arc, true, LV_PART_MAIN);
    lv_obj_remove_flag(arc, LV_OBJ_FLAG_CLICKABLE);
    char t[16]; clock_str(t, sizeof t);
    if(with_np){
        lv_obj_t *blk = R_(parent, 130, 8, 240, 84, 0, 0, LV_OPA_TRANSP);   /* the band swallows touches so nothing underneath is tapped through it */
        lv_obj_add_flag(blk, LV_OBJ_FLAG_CLICKABLE); lv_obj_clear_flag(blk, LV_OBJ_FLAG_GESTURE_BUBBLE);
        lv_obj_add_event_cb(blk, isl_lp, LV_EVENT_LONG_PRESSED, (void *)(intptr_t)g_isl_menu);
        lv_obj_t *np = rot_item(parent, -19.0f, 64, 64); lv_obj_add_flag(np, LV_OBJ_FLAG_OVERFLOW_VISIBLE);   /* the cover turns inside a box 6 css px roomier than itself on every side, so the turning picture is never cut at the box's edge */   /* concentric with the band's rounded left end (the arc starts at -22 deg), so the cover has an even rim all round */
        lv_obj_set_style_radius(np, LV_RADIUS_CIRCLE, 0); lv_obj_set_style_bg_color(np, C(K_LIGHT), 0); lv_obj_set_style_bg_opa(np, LV_OPA_TRANSP, 0);
        if(D && D->now >= 0){ chrome_t *ci = chrome_add(g_isls, np); ci->art = ART_K(AK_SONG, np, D->songs[D->now].g, 6, 6, 52, 52, -1); isl_apply(ci->art); isl_start(); lv_obj_add_event_cb(np, inp_gone, LV_EVENT_DELETE, NULL); }   /* the playing cover, round */
        else { R_(np, 6, 6, 52, 52, -1, 0x2a2b33, LV_OPA_COVER); IC_(np, "npb", 24, 6 + (52 - 24 / 0.72f) / 2, 6 + (52 - 24 / 0.72f) / 2, K_LIGHT); }   /* nothing playing: the cover's disc at the cover's size, with the menu's placeholder glyph in it */
        hit(np, tap_np, NULL); lv_obj_set_ext_click_area(np, S(0));
    }
    lv_obj_t *ck = rot_item(parent, 0.4f, 90, 29);   /* the cover and the battery are mirrored now, so the clock sits on the axis */
    clk_reg(T_(ck, t, 21, 600, K_LIGHT, LV_OPA_COVER, 0, 0, 90, 29, LV_TEXT_ALIGN_CENTER));
    bat_make_curve(parent, 19.0f, 19.0f);   /* the mirror of the cover (which sits at -19 deg): same place on the band, tilted with it (the pill follows the band at 19 deg) */
    g_isl_nk = 0; for(int k = kid0; k < (int)lv_obj_get_child_count(parent) && g_isl_nk < 16; k++) g_isl_kid[g_isl_nk++] = lv_obj_get_child(parent, k);
    return arc;
}
static void stat_row(lv_obj_t *p){   /* menu / genres: bare np, clock, battery at y34 */
    char t[16]; clock_str(t, sizeof t);
    if(D && D->now >= 0){   /* back to Now Playing: the island's larger circle, as an outline */
        lv_obj_t *c = R_(p, 156, 28, 44, 44, -1, 0, LV_OPA_TRANSP);
        lv_obj_set_style_border_width(c, 3, 0); lv_obj_set_style_border_color(c, C(K_LIGHT), 0); lv_obj_set_style_border_opa(c, LV_OPA_COVER, 0);
        hit(c, act_np, NULL); lv_obj_set_ext_click_area(c, S(14));
    } else IC_(p, "np", 16, 177, 37, K_LIGHT);
    clk_reg(T_(p, t, 21, 600, K_LIGHT, LV_OPA_COVER, 218.8f, 35.5f, 70, 25, LV_TEXT_ALIGN_LEFT));
    bat_make(p, 288, 36);
}
static lv_obj_t *qwin_create(lv_obj_t *parent); static void pq_geom(lv_obj_t *win, int h);
/* pulling the mini player up opens the queue: the screen dims under a veil, the pill rides up and fades, the queue rises (commit past 60 css px) */
static struct { lv_obj_t *mini, *veil, *win; int sy, sx, moved, active, h; } g_mp;
static void mp_apply(int h){
    if(!g_mp.mini) return;
    if(h < 0) h = 0; if(h > 360) h = 360;
    g_mp.h = h; float hc = h / 0.72f;
    if(g_mp.veil) lv_obj_set_style_bg_opa(g_mp.veil, (int)(255 * fminf(1.f, hc / 320.f)), 0);
    lv_obj_set_style_translate_y(g_mp.mini, -h, 0);
    lv_obj_set_style_opa(g_mp.mini, (int)(255 * fmaxf(0.f, 1.f - hc / 220.f)), 0);
    pq_geom(g_mp.win, h);
}
static void mp_cleanup(void){
    lv_anim_delete(&g_mp, NULL);
    if(g_mp.win) lv_obj_delete(g_mp.win);
    if(g_mp.veil) lv_obj_delete(g_mp.veil);
    if(g_mp.mini){ lv_obj_set_style_translate_y(g_mp.mini, 0, 0); lv_obj_set_style_opa(g_mp.mini, LV_OPA_COVER, 0); }
    g_mp.win = g_mp.veil = NULL; g_mp.active = 0; g_mp.h = 0;
}
static int mp_active(void){ return g_mp.active; }
void u2_mini_pull_cancel(void){ if(g_mp.active || g_mp.win) mp_cleanup(); }
static void mp_exec(void *o, int32_t v){ (void)o; mp_apply(v); }
extern int g_u2_queue_instant;
static void mp_done_commit(lv_anim_t *a){ (void)a; mp_cleanup(); g_u2_queue_instant = 1; if(A && A->queue) A->queue(); }
static void mp_done_cancel(lv_anim_t *a){ (void)a; mp_cleanup(); }
static void mp_del(lv_event_t *e){
    lv_obj_t *t = lv_event_get_target(e);
    if(t == g_mp.mini){ lv_anim_delete(&g_mp, NULL); memset(&g_mp, 0, sizeof g_mp); }
}
static void mini_slide(lv_obj_t *m, int from, int to, int del_at_end);
static void mini_ev(lv_event_t *e){
    lv_event_code_t c = lv_event_get_code(e); lv_indev_t *in = lv_indev_active(); if(!in) return;
    lv_obj_t *m = lv_event_get_current_target(e);
    lv_point_t p; lv_indev_get_point(in, &p);
    if(c == LV_EVENT_PRESSED && g_mp.mini != m){ lv_anim_delete(&g_mp, NULL); if(g_mp.win || g_mp.veil) mp_cleanup(); memset(&g_mp, 0, sizeof g_mp); g_mp.mini = m; }
    if(g_mp.mini != m) return;
    if(c == LV_EVENT_PRESSED){ g_mp.sy = p.y; g_mp.sx = p.x; g_mp.moved = 0; lv_anim_delete(&g_mp, NULL); if(g_mp.active) mp_cleanup(); }
    else if(c == LV_EVENT_PRESSING){
        int h = g_mp.sy - p.y;
        if(h > 8 || h < -8 || p.x - g_mp.sx > 8 || g_mp.sx - p.x > 8) g_mp.moved = 1;
        if(h > 0 && !g_mp.active && !(g_sw.on && g_sw.kind == SW_MINI)){
            lv_obj_t *par = lv_obj_get_parent(g_mp.mini); g_mp.active = 1;
            g_mp.veil = lv_obj_create(par); lv_obj_remove_style_all(g_mp.veil); lv_obj_set_size(g_mp.veil, 360, 360); lv_obj_set_pos(g_mp.veil, 0, 0);
            lv_obj_clear_flag(g_mp.veil, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
            lv_obj_set_style_bg_color(g_mp.veil, lv_obj_get_style_bg_color(par, 0), 0); lv_obj_set_style_bg_opa(g_mp.veil, 0, 0);
            lv_obj_move_foreground(g_mp.mini);
            g_mp.win = qwin_create(par);
        }
        if(g_mp.active) mp_apply(h);
    } else if(c == LV_EVENT_RELEASED || c == LV_EVENT_PRESS_LOST){
        if(!g_mp.active){   /* a swipe down tucks the pill away; the next song, or any other page, brings it back */
            if(c == LV_EVENT_RELEASED && p.y - g_mp.sy > 14 && p.y - g_mp.sy > (p.x > g_mp.sx ? p.x - g_mp.sx : g_mp.sx - p.x) * 1.2f && !(g_sw.on && g_sw.kind == SW_MINI)){ lv_obj_add_flag(m, LV_OBJ_FLAG_USER_1); mini_slide(m, 0, 100, 0); }
            return; }
        int h = g_mp.h, commit = h / 0.72f > 60;
        lv_anim_t an; lv_anim_init(&an); lv_anim_set_exec_cb(&an, mp_exec); lv_anim_set_var(&an, &g_mp);
        lv_anim_set_values(&an, h, commit ? 360 : 0); lv_anim_set_duration(&an, commit ? 260 : 220);
        lv_anim_set_path_cb(&an, lv_anim_path_ease_out);
        lv_anim_set_completed_cb(&an, commit ? mp_done_commit : mp_done_cancel); lv_anim_start(&an);
    }
}
static void mini_gone(lv_event_t *e){ chrome_drop(g_minis, lv_event_get_target(e)); }
static lv_obj_t *g_mini_wait;   /* a page built while nothing played: its pill is made the moment a song starts */
static void mini_wait_gone(lv_event_t *e){ if(g_mini_wait == lv_event_get_target(e)) g_mini_wait = NULL; }
static void mini_slide_exec(void *o, int32_t v){ lv_obj_set_style_translate_y(o, S(v), 0); lv_obj_set_style_opa(o, (int)(242 * (100 - v) / 100), 0); }   /* v: how far it is tucked away, 0 (in place) .. 100 (below the screen edge, clear) */
static void mini_slide(lv_obj_t *m, int from, int to, int del_at_end){
    lv_anim_delete(m, mini_slide_exec); lv_anim_t a; lv_anim_init(&a); lv_anim_set_var(&a, m); lv_anim_set_exec_cb(&a, mini_slide_exec);
    lv_anim_set_values(&a, from, to); lv_anim_set_duration(&a, 260); lv_anim_set_path_cb(&a, lv_anim_path_ease_out); (void)del_at_end; lv_anim_start(&a);
}
lv_obj_t *u2_mini(lv_obj_t *parent){
    if(!D || D->now < 0){ g_mini_wait = parent; if(parent) lv_obj_add_event_cb(parent, mini_wait_gone, LV_EVENT_DELETE, NULL); return NULL; }
    const u2_song *s = &D->songs[D->now];
    lv_obj_t *m = R_(parent, 115, 400, 270, 58, 29, 0x000000, 242); skin_box(m, "mini");
    chrome_t *cm = chrome_add(g_minis, m); lv_obj_add_event_cb(m, mini_gone, LV_EVENT_DELETE, NULL);
    lv_obj_set_ext_click_area(m, S(22));   /* a generous catch zone: the pull-up for the queue starts a little below the pill too */
    hit(m, tap_np, NULL); swipe_attach(m, SW_MINI, 0); hint_arm(H_MINI, m, HK_ROW, -(S(18) + 11));
    lv_obj_add_event_cb(m, mini_ev, LV_EVENT_ALL, NULL); lv_obj_add_event_cb(m, mp_del, LV_EVENT_DELETE, NULL);
    cm->art = ART_K(AK_SONG, m, s->g, 8, 7, 44, 44, -1);
    cm->tt = T_(m, s->title, 22, 600, K_LIGHT, LV_OPA_COVER, 64, 16, 141, 26, LV_TEXT_ALIGN_LEFT);
    lv_obj_t *b = R_(m, 217, 6, 46, 46, -1, K_LIGHT, LV_OPA_COVER);
    { lv_obj_t *ms = skin_sprite(b, "miniskip", U2W_MINISKIP, 0, 0); if(ms){ lv_obj_set_style_bg_opa(b, LV_OPA_TRANSP, 0); lv_obj_remove_flag(ms, LV_OBJ_FLAG_CLICKABLE); } else IC_(b, "next", 14, 13, 13, K_INK); }   /* a theme's own skip button (disc and glyph), else the stock disc */
    hit(b, act_next, NULL); lv_obj_set_ext_click_area(b, S(8));
    return m;
}
/* Apple-style press: the control dips to ~94% as the finger lands and springs back, with a small overshoot, when it lifts */
static void pfx_exec(void *o, int32_t v){ lv_obj_set_style_transform_scale(o, v, 0); }
static void pfx_ev(lv_event_t *e){
    lv_obj_t *o = lv_event_get_target(e); lv_event_code_t c = lv_event_get_code(e);
    if(c != LV_EVENT_PRESSED && c != LV_EVENT_RELEASED && c != LV_EVENT_PRESS_LOST) return;
    lv_obj_set_style_transform_pivot_x(o, lv_obj_get_width(o) / 2, 0); lv_obj_set_style_transform_pivot_y(o, lv_obj_get_height(o) / 2, 0);
    int cur = lv_obj_get_style_transform_scale_x(o, 0); if(cur < 100) cur = 256;
    lv_anim_delete(o, pfx_exec); lv_anim_t a; lv_anim_init(&a); lv_anim_set_var(&a, o); lv_anim_set_exec_cb(&a, pfx_exec);
    if(c == LV_EVENT_PRESSED){ lv_anim_set_values(&a, cur, 238); lv_anim_set_duration(&a, 110); lv_anim_set_path_cb(&a, lv_anim_path_ease_out); }
    else { lv_anim_set_values(&a, cur, 256); lv_anim_set_duration(&a, 360); lv_anim_set_path_cb(&a, lv_anim_path_overshoot); }
    lv_anim_start(&a);
}
static void press_fx(lv_obj_t *o){ lv_obj_add_event_cb(o, pfx_ev, LV_EVENT_ALL, NULL); }
void u2_chrome_sync(void){
    { static int was, base; extern int ui_backlight_written(void); extern void ui_backlight(int v); int now = u2_saver(); if(now != was){ was = now; u2_toast(tr(now ? "Battery saver on" : "Battery saver off")); if(now){ base = ui_backlight_written(); if(base > 8) ui_backlight(base * 82 / 100); else base = 0; } else if(base > 0){ ui_backlight(base); base = 0; } } }   /* low battery: the screen dims a little, and comes back with the charge */
    { extern void u2dev_batt_poll(void); u2dev_batt_poll(); }
    bat_sync();
    if(!D || D->now < 0) return; const u2_song *s = &D->songs[D->now];
    static int last_now = -2, last_ser = -1; int newsong = D->now != last_now || D->now_ser != last_ser; last_now = D->now; last_ser = D->now_ser;
    if(g_mini_wait && lv_obj_is_valid(g_mini_wait)){ lv_obj_t *par = g_mini_wait; g_mini_wait = NULL; lv_obj_t *m = u2_mini(par); if(m){ lv_obj_move_foreground(m); mini_slide(m, -100, 0, 0); } }
    else if(newsong) for(int i = 0; i < 8; i++){ chrome_t *c = &g_minis[i]; if(c->p && lv_obj_is_valid(c->p) && lv_obj_has_flag(c->p, LV_OBJ_FLAG_USER_1)){ lv_obj_remove_flag(c->p, LV_OBJ_FLAG_USER_1); mini_slide(c->p, 100, 0, 0); } }
    for(int i = 0; i < 8; i++){ chrome_t *c = &g_minis[i]; if(!c->p || !lv_obj_is_valid(c->p) || !c->tt) continue;
        lv_label_set_text(c->tt, s->title); if(c->art) lv_obj_delete(c->art); c->art = ART_K(AK_SONG, c->p, s->g, 8, 7, 44, 44, -1); lv_obj_move_to_index(c->art, 0); }
    for(int i = 0; i < 8; i++){ chrome_t *c = &g_isls[i]; if(!c->p || !lv_obj_is_valid(c->p)) continue;
        if(c->art) lv_obj_delete(c->art); c->art = ART_K(AK_SONG, c->p, s->g, 6, 6, 52, 52, -1); isl_apply(c->art); }
}
static int g_tabpulse = -1;   /* the tab just tapped: its new pill pops when the page is rebuilt */
static void tabs(lv_obj_t *root, int on, lv_event_cb_t cb){
    static const char *N[3] = { "Albums", "Artists", "Genres" };
    for(int i = 0; i < 3; i++){
        lv_obj_t *b = R_(root, 86 + i * 112, 83, 104, 36, 9, on == i ? K_LIGHT : K_PILL, LV_OPA_COVER); skin_box(b, on == i ? "tabon" : "taboff");
        T_(b, tr(N[i]), 18, on == i ? 700 : 600, on == i ? K_INK : K_PILLTX, LV_OPA_COVER, 0, 0, 104, 36, LV_TEXT_ALIGN_CENTER);
        hit(b, cb, (void *)(intptr_t)i); lv_obj_set_ext_click_area(b, 3); press_fx(b);
        if(g_tabpulse == i){ g_tabpulse = -1; pulse(b, 26); }
    }
}

/* ---- rim scrollbar: track arc -28..28 deg at r236, thumb arc over it --------------------------------------------- */
typedef struct { lv_obj_t *trk, *thm, *bub, *bl, *ln; float lastb, bx, by, tl; int hold; lv_point_precise_t lp[2]; } sb_t;
static sb_t *g_sb_last;
/* scroll bubble: held on the rim bar it shows the letter in a pill tied to the thumb by a line, the thumb itself swells */
static void bub_exec(void *o, int32_t v){ lv_obj_set_style_opa(o, v, 0); lv_obj_t *l = lv_obj_get_user_data(o); if(l) lv_obj_set_style_opa(l, v, 0); }
static void thm_exec(void *o, int32_t v){ lv_obj_set_style_arc_width(o, v, LV_PART_MAIN); }
static void bub_del(lv_event_t *e){ lv_anim_delete(lv_event_get_target(e), bub_exec); }
static void bub_make(lv_obj_t *p, sb_t *s, float bx, float by){
    s->bx = bx; s->by = by; s->lastb = -1; s->hold = 0;
    s->ln = lv_line_create(p); lv_obj_remove_flag(s->ln, LV_OBJ_FLAG_CLICKABLE); lv_obj_set_pos(s->ln, 0, 0);   /* from the pill to the middle of the thumb (set in bub_show) */
    lv_obj_set_style_line_width(s->ln, S(6), 0); lv_obj_set_style_line_opa(s->ln, LV_OPA_COVER, 0); lv_obj_set_style_line_color(s->ln, C(K_LIGHT), 0); lv_obj_set_style_line_rounded(s->ln, true, 0);
    s->lp[0] = (lv_point_precise_t){ S(bx + 30), S(200) }; s->lp[1] = (lv_point_precise_t){ S(440), S(200) }; lv_line_set_points(s->ln, s->lp, 2); s->tl = 28;
    s->bub = R_(p, bx - 32, 200, 64, 56, 28, K_LIGHT, LV_OPA_COVER); skin_box(s->bub, "bubble");
    s->bl = T_(s->bub, "A", 34, 700, K_INK, LV_OPA_COVER, 0, 0, 64, 56, LV_TEXT_ALIGN_CENTER);
    lv_obj_set_style_opa(s->bub, 0, 0); lv_obj_set_style_opa(s->ln, 0, 0); lv_obj_remove_flag(s->bub, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_user_data(s->bub, s->ln);
    lv_obj_add_event_cb(s->bub, bub_del, LV_EVENT_DELETE, NULL);
}
static void bub_show(sb_t *s, float frac, const char *txt){
    if(!s->bub) return;
    if(!s->hold){ s->lastb = frac; return; }                          /* only while the bar itself is held */
    s->lastb = frac; if(strcmp(lv_label_get_text(s->bl), txt)){ lv_label_set_text(s->bl, txt); pulse(s->bub, 38); }   /* A -> B: the pill ticks */
    float cy = s->by >= 0 ? s->by : 139.f + frac * 222.f; cy = fminf(352.f, fmaxf(150.f, cy));
    lv_obj_set_pos(s->bub, S(s->bx - 32), S(cy - 28));
    {   /* the line points at the middle of the thumb, wherever it sits on the rim */
        float tca = (-28.f + (56.f - s->tl) * frac + s->tl / 2.f) * 3.14159265f / 180.f, tx = 250.f + 236.f * cosf(tca), ty = 250.f + 236.f * sinf(tca);   /* the rim arc counts from 3 o'clock, clockwise */
        s->lp[0] = (lv_point_precise_t){ S(s->bx + 30), S(cy) }; s->lp[1] = (lv_point_precise_t){ S(tx), S(ty) }; lv_line_set_points(s->ln, s->lp, 2);
    }
    lv_anim_delete(s->bub, bub_exec); lv_obj_set_style_opa(s->bub, 255, 0); lv_obj_set_style_opa(s->ln, 255, 0);
}
static void sb_hold(sb_t *s, int on){
    if(!s->thm) return; s->hold = on; if(s->trk) lv_obj_set_style_arc_opa(s->trk, on ? 255 : 127, LV_PART_MAIN);   /* the arc is half see-through until it is held */
    lv_anim_delete(s->thm, thm_exec);
    lv_anim_t a; lv_anim_init(&a); lv_anim_set_var(&a, s->thm); lv_anim_set_exec_cb(&a, thm_exec);
    lv_anim_set_values(&a, lv_obj_get_style_arc_width(s->thm, LV_PART_MAIN), on ? S(28) : S(16)); lv_anim_set_duration(&a, 170);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out); lv_anim_start(&a);
    if(!on && s->bub){
        lv_anim_delete(s->bub, bub_exec); lv_anim_t b; lv_anim_init(&b); lv_anim_set_var(&b, s->bub); lv_anim_set_exec_cb(&b, bub_exec);
        int cur = lv_obj_get_style_opa(s->bub, 0); if(cur <= 0) return;   /* never shown (pages with no letters): nothing to fade - starting from 255 flashed an "A" and a line */
        lv_anim_set_values(&b, cur, 0); lv_anim_set_delay(&b, 120); lv_anim_set_duration(&b, 260); lv_anim_start(&b);
    }
}
static void letter_of(const char *t, char *o){ char c = t && t[0] ? t[0] : '#'; if(c >= 'a' && c <= 'z') c -= 32; if(!(c >= 'A' && c <= 'Z')) c = '#'; o[0] = c; o[1] = 0; }
/* squash-and-stretch pop: wider and shorter for a frame, then settles with a little overshoot (dots, album covers, menu rows) */
static void pulse_exec(void *o, int32_t v){ lv_obj_set_style_transform_scale(o, 256 + v, 0); }
static void pulse_ms(lv_obj_t *o, int amt, int ms){
    lv_obj_set_style_transform_pivot_x(o, lv_obj_get_width(o) / 2, 0); lv_obj_set_style_transform_pivot_y(o, lv_obj_get_height(o) / 2, 0);
    lv_anim_delete(o, pulse_exec);
    lv_anim_t a; lv_anim_init(&a); lv_anim_set_var(&a, o); lv_anim_set_exec_cb(&a, pulse_exec);
    lv_anim_set_values(&a, amt, 0); lv_anim_set_duration(&a, ms); lv_anim_set_path_cb(&a, lv_anim_path_overshoot); lv_anim_start(&a);
}
static void pulse(lv_obj_t *o, int amt){ pulse_ms(o, amt, 230); }
static void sb_make(lv_obj_t *p, sb_t *s){
    lv_obj_t *a[2];
    for(int k = 0; k < 2; k++){
        a[k] = lv_arc_create(p); lv_obj_remove_style_all(a[k]);
        { float D2 = k ? 488 : 484; /* LVGL strokes inward from size/2: centre line r236 like the prototype's path */
          lv_obj_set_size(a[k], S(D2), S(D2)); lv_obj_set_pos(a[k], S(250) - S(D2) / 2, S(250) - S(D2) / 2); }
        lv_arc_set_rotation(a[k], 0); lv_arc_set_range(a[k], 0, 1); lv_arc_set_value(a[k], 0);
        lv_obj_set_style_arc_width(a[k], S(k ? 16 : 12), LV_PART_MAIN); lv_obj_set_style_arc_rounded(a[k], true, LV_PART_MAIN);
        lv_obj_set_style_arc_color(a[k], C(k ? K_SBTHM : K_SBTRK), LV_PART_MAIN); u2_bind(a[k], 3, k ? 6 : 3, 0);
        lv_obj_remove_flag(a[k], LV_OBJ_FLAG_CLICKABLE);
    }
    lv_arc_set_bg_angles(a[0], 332, 28);
    s->trk = a[0]; s->thm = a[1]; lv_obj_set_style_arc_opa(a[0], 127, LV_PART_MAIN);
    bub_make(p, s, 352, -1); g_sb_last = s;
}
static void sb_set(sb_t *s, float frac, float view){
    float L = fminf(40.f, fmaxf(12.f, 56.f * view)); s->tl = L;
    if(frac < 0) frac = 0; if(frac > 1) frac = 1;
    float a1 = -28 + (56 - L) * frac, a2 = a1 + L;
    int s1 = (int)lrintf(a1 < 0 ? 360 + a1 : a1), s2 = (int)lrintf(a2 < 0 ? 360 + a2 : a2);
    lv_arc_set_bg_angles(s->thm, s1 % 360, s2 % 360);
}

/* the rim scrollbar is also a handle: a finger on the right rim scrubs the list (track spans y 139..361 css) */
/* dragging the bar: move the finger away from the rim and the same travel moves the list less - finer control (down to a quarter) */
static float g_sbf_pos; static int g_sbf_y;
static float sb_fine_k(lv_point_t p){ float away = (float)(S(446) - p.x); if(away < 0) away = 0; float t = away / 110.f; if(t > 1) t = 1; return 1.f - .75f * t; }
static float sb_frac_at(lv_point_t p){ float f = (p.y / 0.72f - 139.f) / 222.f; return f < 0 ? 0 : f > 1 ? 1 : f; }
typedef struct { lv_obj_t *sc; sb_t *sb; } sbz_t;
static void sbz_free(lv_event_t *e){ lv_free(lv_event_get_user_data(e)); }
static void sbz_ev(lv_event_t *e){
    lv_event_code_t c = lv_event_get_code(e); lv_indev_t *in = lv_indev_active(); if(!in) return;
    sbz_t *z = lv_event_get_user_data(e); lv_obj_t *sc = z ? z->sc : NULL; if(!sc) return;
    if(c == LV_EVENT_RELEASED || c == LV_EVENT_PRESS_LOST){ if(z->sb) sb_hold(z->sb, 0); return; }
    if(c != LV_EVENT_PRESSED && c != LV_EVENT_PRESSING) return;
    if(c == LV_EVENT_PRESSED && z->sb && lv_obj_get_scroll_bottom(sc) + lv_obj_get_scroll_y(sc) > 2) sb_hold(z->sb, 1);
    lv_point_t p; lv_indev_get_point(in, &p);
    int mx = (int)lv_obj_get_scroll_bottom(sc) + (int)lv_obj_get_scroll_y(sc); if(mx <= 2) return;
    if(c == LV_EVENT_PRESSED){ g_sbf_pos = sb_frac_at(p) * mx; g_sbf_y = p.y; }   /* the list jumps to the finger once, then the finger moves it by travel */
    else { g_sbf_pos += (p.y - g_sbf_y) / 0.72f / 222.f * mx * sb_fine_k(p); g_sbf_y = p.y; if(g_sbf_pos < 0) g_sbf_pos = 0; if(g_sbf_pos > mx) g_sbf_pos = (float)mx; }
    lv_obj_scroll_to_y(sc, (int)g_sbf_pos, LV_ANIM_OFF);
}
static lv_obj_t *sb_zone(lv_obj_t *root, lv_obj_t *sc){
    lv_obj_t *z = lv_obj_create(root); lv_obj_remove_style_all(z);
    lv_obj_set_pos(z, S(446), S(125)); lv_obj_set_size(z, 360 - S(446), S(250));
    lv_obj_clear_flag(z, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_GESTURE_BUBBLE); lv_obj_add_flag(z, LV_OBJ_FLAG_CLICKABLE);
    sbz_t *d = lv_malloc(sizeof *d); d->sc = sc; d->sb = g_sb_last; g_sb_last = NULL;
    lv_obj_add_event_cb(z, sbz_ev, LV_EVENT_ALL, d); lv_obj_add_event_cb(z, sbz_free, LV_EVENT_DELETE, d);
    return z;
}
/* every long page: a thumb that follows the list and can be dragged */
typedef struct { sb_t sb; lv_obj_t *sc; } gsb_t;
static void gsb_upd(lv_event_t *e){
    gsb_t *g = lv_event_get_user_data(e); lv_obj_t *c = g->sc;
    int mx = (int)lv_obj_get_scroll_bottom(c) + (int)lv_obj_get_scroll_y(c), h = lv_obj_get_height(c); if(mx < 1) mx = 1;
    int none = (int)lv_obj_get_scroll_bottom(c) + (int)lv_obj_get_scroll_y(c) <= 2;   /* nothing to scroll: no bar at all */
    if(g->sb.trk){ if(none) lv_obj_add_flag(g->sb.trk, LV_OBJ_FLAG_HIDDEN); else lv_obj_remove_flag(g->sb.trk, LV_OBJ_FLAG_HIDDEN); }
    if(g->sb.thm){ if(none) lv_obj_add_flag(g->sb.thm, LV_OBJ_FLAG_HIDDEN); else lv_obj_remove_flag(g->sb.thm, LV_OBJ_FLAG_HIDDEN); }
    sb_set(&g->sb, (float)lv_obj_get_scroll_y(c) / mx, (float)h / (h + mx));
}
static void gsb_del(lv_event_t *e){ lv_free(lv_event_get_user_data(e)); }
static gsb_t *g_gsb_last;
static void gsb_attach(lv_obj_t *root, lv_obj_t *sc){
    gsb_t *g = lv_malloc(sizeof *g); g_gsb_last = g; g->sc = sc; sb_make(root, &g->sb); sb_set(&g->sb, 0, .4f);
    lv_obj_add_event_cb(sc, gsb_upd, LV_EVENT_SCROLL, g); lv_obj_add_event_cb(sc, gsb_upd, LV_EVENT_LAYOUT_CHANGED, g);
    lv_obj_add_event_cb(sc, gsb_del, LV_EVENT_DELETE, g);
    sb_zone(root, sc);
}

/* ---- tap/drag helper: drag distance in css px, snap on release ---------------------------------------------------- */
typedef struct { float v, v0; int sx, sy, moved, pending; float vel, pv; uint32_t pt; } drag_t;   /* vel: rows per second, smoothed over the last few touch samples (the flick) */

/* ---- wheels: the menu, and the genre list (same geometry; the genre list adds a count column and a sub-heading) ----------- */
#define WMAX 64
typedef struct {
    lv_obj_t *root, *row[WMAX], *lab[WMAX], *cnt[WMAX], *ico[WMAX], *icf[WMAX], *rbg[WMAX], *hl, *dot[8];
    sb_t sb; drag_t md; int n; const char *const *items; const int *counts; const char *sub; int menu;
} wheel_t;
/* the prototype's five, plus the stock screens it has no page for (Library = playlists / favourites / folders / books / history) */
static const char *const MENU[7] = { "Library", "Home", "Now Playing", "USB DAC", "Themes", "Search", "Settings" };
static wheel_t g_menu, g_gen;
static uint32_t g_wtc = 0x15161b;   /* the text colour inside the highlight: dark or white, whichever reads on the gradient */
static float lerpf(float a, float b, float t){ return a + (b - a) * t; }
#define WS0 .91f      /* the resting row scale (the old off-centre size) */
#define WGROW .0989f  /* centre = 1/.91 of the resting size */
static void wheel_ink(void){ const u2_roles *r = u2r(); if(!(D && D->now >= 0)){ g_wtc = 0x15161b; return; }
    int mr = (((r->a1 >> 16) & 255) + ((r->a2 >> 16) & 255)) / 2, mg = (((r->a1 >> 8) & 255) + ((r->a2 >> 8) & 255)) / 2, mb = ((r->a1 & 255) + (r->a2 & 255)) / 2; uint32_t mc = (uint32_t)(mr << 16 | mg << 8 | mb);
    g_wtc = cr_(mc, 0x101010) >= cr_(mc, 0xffffff) ? 0x101010 : 0xffffff; }
static void wheel_layout(wheel_t *w){
    float v = w->md.v; wheel_ink();
    for(int i = 0; i < w->n; i++){
        float d = i - v, ad = fabsf(d), y = 268 + d * 65, dy = y - 250, half = sqrtf(fmaxf(0, 62500 - dy * dy)), left = 250 - half + 52;
        float op = ad <= 1 ? 1 - .2f * ad : ad <= 2 ? .8f - .3f * (ad - 1) : fmaxf(0, .5f - .5f * (ad - 2));
        float t = fminf(1, fmaxf(0, 1 - ad * 1.8f));   /* how inverted the row is: 0 = plain, 1 = fully in the centre band */
        uint32_t col = ((uint32_t)lrintf(lerpf(240, (g_wtc >> 16) & 255, t)) << 16) | ((uint32_t)lrintf(lerpf(241, (g_wtc >> 8) & 255, t)) << 8) | (uint32_t)lrintf(lerpf(246, g_wtc & 255, t));
        lv_obj_t *r = w->row[i];
        if(op < .02f){ lv_obj_add_flag(r, LV_OBJ_FLAG_HIDDEN); if(w->rbg[i]) lv_obj_add_flag(w->rbg[i], LV_OBJ_FLAG_HIDDEN); continue; }   /* off the wheel: no layout, no draw */
        /* every row is the same size; only the inversion grows it, in proportion (a fixed font, scaled as a whole: no per-frame font churn) */
        lv_obj_set_pos(r, S(left), S(y - 29 * WS0));
        lv_obj_set_style_transform_scale(r, (int)lrintf(256 * (1 + WGROW * t)), 0);
        lv_obj_set_style_opa(r, (int)lrintf(255 * op), 0);
        if(w->rbg[i]){ lv_obj_t *g = w->rbg[i]; lv_obj_set_pos(g, S(left), S(y - 29 * WS0)); lv_obj_set_style_transform_scale(g, (int)lrintf(256 * (1 + WGROW * t)), 0); lv_obj_set_style_opa(g, (int)lrintf(255 * op), 0); lv_obj_remove_flag(g, LV_OBJ_FLAG_HIDDEN); }   /* the row's picture rides under the selector */
        lv_obj_set_style_text_color(w->lab[i], C(col), 0);
        if(w->cnt[i]) lv_obj_set_style_text_color(w->cnt[i], C(col), 0);
        if(w->ico[i]){   /* the row's glyph inverts with its text, and fills in as it reaches the centre: outline off-centre, solid in the band */
            lv_obj_set_style_image_recolor(w->ico[i], C(col), 0); lv_obj_set_style_opa(w->ico[i], (int)lrintf(255 * (1 - t)), 0);
            lv_obj_set_style_image_recolor(w->icf[i], C(col), 0); lv_obj_set_style_opa(w->icf[i], (int)lrintf(255 * t), 0); }
        lv_obj_remove_flag(r, LV_OBJ_FLAG_HIDDEN);
    }
    sb_set(&w->sb, w->n > 1 ? v / (w->n - 1) : 0, 1.f / w->n * 1.2f);
    if(w->dot[0]){ int cur = (int)lrintf(v); float y0 = (180.f - (w->n - 1) * 6.5f) / 0.72f;
        for(int i = 0; i < w->n && i < 8; i++) if(w->dot[i]){
            if(w->menu && i == 4){ float d = cur == 4 ? 17.f : 13.f; lv_obj_set_size(w->dot[i], S(d), S(d)); lv_obj_set_pos(w->dot[i], S(478 + 4.5f - d / 2), S(y0 + i * 18.f + 4.5f - d / 2)); }
            skin_dot(w->dot[i], i == cur, u2r()->a1, u2r()->line); } }   /* the menu's dots: the current one in the accent */
}
static void menu_relayout(void){ wheel_t *W[2] = { &g_menu, &g_gen }; for(int k = 0; k < 2; k++){ wheel_t *w = W[k]; if(w->n > 0 && w->row[0] && lv_obj_is_valid(w->row[0])) wheel_layout(w); } }
static void wheel_anim_cb(void *o, int32_t val){ wheel_t *w = o; w->md.v = val / 1000.f; wheel_layout(w); }
static void wheel_snap(wheel_t *w, float to){
    lv_anim_t a; lv_anim_init(&a); lv_anim_set_var(&a, w); lv_anim_set_exec_cb(&a, wheel_anim_cb);
    lv_anim_set_values(&a, (int)(w->md.v * 1000), (int)(to * 1000)); { float dd = fabsf(to - w->md.v); int du = 220 + (int)(dd * 70.f); if(du > 520) du = 520; lv_anim_set_duration(&a, du); } lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    lv_anim_start(&a);
}
static void wheel_row_del(lv_event_t *e){ lv_anim_delete(lv_event_get_user_data(e), wheel_anim_cb); }   /* its rows are going: a running snap must not touch them */
static void wheel_pick(wheel_t *w, int i){ if(w->menu){ if(A && A->menu) A->menu(i); } else if(A && A->open_genre) A->open_genre(i); }
static void wheel_go(void *ud){ wheel_t *w = ud; if(!w || !w->root || !lv_obj_is_valid(w->root) || w->md.pending < 0) return; int i = w->md.pending; w->md.pending = -1; wheel_pick(w, i); }
static void wheel_ev(lv_event_t *e){
    wheel_t *w = lv_event_get_user_data(e);
    lv_event_code_t c = lv_event_get_code(e); lv_indev_t *in = lv_indev_active(); if(!in) return;
    lv_point_t p; lv_indev_get_point(in, &p);
    if(c == LV_EVENT_PRESSED){ lv_anim_delete(w, wheel_anim_cb); w->md.sx = p.x; w->md.sy = p.y; w->md.v0 = w->md.v; w->md.moved = 0; w->md.vel = 0; w->md.pv = w->md.v; w->md.pt = lv_tick_get(); }
    else if(c == LV_EVENT_PRESSING){
        float dy = (p.y - w->md.sy) / 0.72f;
        if((fabsf(dy) > 10 || fabsf((p.x - w->md.sx) / 0.72f) > 10) && !w->md.moved && mouse_claim(M_WHEEL, w)) w->md.moved = 1;   /* a sideways slide (the Back swipe) is no tap either: it must not open the row it ends on */
        if(w->md.moved){ w->md.v = fminf(w->n - 1 + .3f, fmaxf(-.3f, w->md.v0 - dy / 65.f)); wheel_layout(w);
            uint32_t nt = lv_tick_get(), dt = nt - w->md.pt; if(dt >= 16){ float inst = (w->md.v - w->md.pv) * 1000.f / dt; w->md.vel = w->md.vel * .6f + inst * .4f; w->md.pv = w->md.v; w->md.pt = nt; } }
    } else if(c == LV_EVENT_LONG_PRESSED){
        if(w->menu && !w->md.moved && p.y < 80 && A && A->debug) A->debug();
    } else if(c == LV_EVENT_PRESS_LOST){ mouse_release(M_WHEEL, w);
    } else if(c == LV_EVENT_RELEASED){ mouse_release(M_WHEEL, w);
        if(w->md.moved){ float vel = lv_tick_elaps(w->md.pt) > 120 ? 0.f : w->md.vel;   /* a finger that rested before lifting is no flick */
            float tgt = w->md.v + vel * .22f; if(fabsf(vel) < 3.f) tgt = w->md.v;   /* a flick carries on for about a fifth of a second of its speed, then snaps to a row (like a picker wheel) */
            wheel_snap(w, fminf(w->n - 1, fmaxf(0, roundf(tgt)))); return; }
        float yc = p.y / 0.72f, bd = 1e9; int pick = -1;       /* a tap: the row under the finger */
        for(int i = 0; i < w->n; i++){ float y = 268 + (i - w->md.v) * 65, d = fabsf(yc - y); if(d < 32 && d < bd){ bd = d; pick = i; } }
        if(pick >= 0){ wheel_snap(w, (float)pick); if(w->hl) pulse(w->hl, 22); w->md.pending = pick; later(wheel_go, w, 110); }
    }
}
static void wheel_sbz(lv_event_t *e){
    wheel_t *w = lv_event_get_user_data(e); lv_event_code_t c = lv_event_get_code(e); lv_indev_t *in = lv_indev_active(); if(!in) return;
    lv_point_t p; lv_indev_get_point(in, &p);
    if(c == LV_EVENT_PRESSED || c == LV_EVENT_PRESSING){ lv_anim_delete(w, wheel_anim_cb); float mxv = (float)(w->n > 1 ? w->n - 1 : 0);
        if(c == LV_EVENT_PRESSED){ g_sbf_pos = sb_frac_at(p) * mxv; g_sbf_y = p.y; } else { g_sbf_pos += (p.y - g_sbf_y) / 0.72f / 222.f * mxv * sb_fine_k(p); g_sbf_y = p.y; if(g_sbf_pos < 0) g_sbf_pos = 0; if(g_sbf_pos > mxv) g_sbf_pos = mxv; }
        w->md.v = g_sbf_pos; wheel_layout(w); }
    else if(c == LV_EVENT_RELEASED || c == LV_EVENT_PRESS_LOST) wheel_snap(w, fminf(w->n - 1, fmaxf(0, roundf(w->md.v))));
}
/* the "Themes" label in the menu rides the same little sine wave as "Random album": one label per letter. The original label stays (empty) so the wheel keeps styling it;
 * the letters copy its colour and opacity every tick, so they follow the highlight like any other item. */
static lv_obj_t *g_mw_src, *g_mw_l[24]; static int g_mw_n; static lv_timer_t *g_mw_tm;
static void mw_gone(void){ g_mw_n = 0; g_mw_src = NULL; if(g_mw_tm){ lv_timer_delete(g_mw_tm); g_mw_tm = NULL; } }
static void mw_del(lv_event_t *e){ (void)e; mw_gone(); }
static void mw_cb(lv_timer_t *t){
    (void)t; if(!g_mw_src) return; float tm = lv_tick_get() / 1000.f;
    lv_color_t c = lv_obj_get_style_text_color(g_mw_src, 0); lv_opa_t o = lv_obj_get_style_text_opa(g_mw_src, 0);
    for(int i = 0; i < g_mw_n; i++){ float sv = sinf(tm * 3.1f + i * .62f), up = (1.f - sv) * .5f;   /* up: 1 at the top of the curve */
        lv_obj_set_style_translate_y(g_mw_l[i], (int)lrintf(S(2.0f) * sv), 0); lv_obj_set_style_text_color(g_mw_l[i], theme_color_from_rgb(mixc(lv_color_to_u32(c) & 0xffffff, u2r()->a1, .47f * up * up)), 0); lv_obj_set_style_text_opa(g_mw_l[i], o, 0); }
}
static void mw_make(lv_obj_t *row, lv_obj_t *lab, const char *txt, const lv_font_t *f, int x, int y){
    mw_gone(); int of[24], ln[24], n = u8_split(txt, of, ln, 24); g_mw_n = n; g_mw_src = lab; lv_label_set_text(lab, "");
    for(int i = 0; i < n; i++){
        char c[8] = { 0 }; memcpy(c, txt + of[i], ln[i]); lv_obj_t *l = lv_label_create(row); g_mw_l[i] = l; lv_label_set_text(l, c); lv_obj_set_style_text_font(l, f, 0);
        lv_obj_set_pos(l, x, y); x += lv_text_get_width(c, ln[i], f, 0);
    }
    lv_obj_add_event_cb(row, mw_del, LV_EVENT_DELETE, NULL);
    g_mw_tm = lv_timer_create(mw_cb, 33, NULL); vt_dark(g_mw_tm); mw_cb(g_mw_tm);
}
/* the way out of a freshly set theme: a small round "back" button on the menu that returns to the default theme. It shows on the first visit to the menu after a theme is
 * kept and goes after a few seconds if ignored, or when the menu is left (g_rev: 0 none, 1 armed by a keep, 2 showing). */
#include "ui2_rev_icon.h"
static lv_obj_t *g_revb; static int g_revx0, g_revdx, g_revdrag;
#define REV_MS 6000   /* a brief undo, not a button: it leaves by itself when ignored */
static int g_rev, g_revgen, g_revnew; static uint32_t g_revdl;
static void rev_x_cb(void *o, int32_t v){ lv_obj_set_x(o, v); } static void rev_xy_cb(void *o, int32_t v){ lv_obj_set_pos(o, v, S(76) - (S(88) - v)); }   /* rest spot (88,76); v runs along the 45 degree line from the upper left */

static void rev_arm(void){ g_rev = 1; g_revgen++; }
static void rev_enter(void){   /* every time the menu is opened */
    if(g_rev == 1){ g_rev = 2; g_revnew = 1; g_revdl = lv_tick_get() + REV_MS + 420; } else if(g_rev == 2) g_rev = 0;   /* the deadline lives here; the button's own slide-out animation honours it, so a menu rebuild cannot lose it */
}
static void wheel_build(wheel_t *w);
static void rev_x_cb(void *o, int32_t v);
static void rev_del_cb(lv_anim_t *a);
static void rev_gone_cb(lv_anim_t *a){ g_rev = 0; if(g_revb == (lv_obj_t *)a->var) g_revb = NULL; lv_obj_delete_async((lv_obj_t *)a->var); }
static void rev_slide_out(lv_obj_t *b, int delay){   /* ignored: leaves by itself, the way it came. Owned by the button, so it dies with it */
    lv_anim_delete(b, rev_x_cb); lv_anim_t a; lv_anim_init(&a); lv_anim_set_var(&a, b); lv_anim_set_exec_cb(&a, rev_x_cb);
    lv_anim_set_values(&a, S(88), -S(90)); lv_anim_set_delay(&a, delay); lv_anim_set_duration(&a, 240); lv_anim_set_path_cb(&a, lv_anim_path_ease_in); lv_anim_set_completed_cb(&a, rev_gone_cb); lv_anim_start(&a);
}
static void rev_tap(lv_event_t *e){ (void)e; g_rev = 0; th_set(NULL); u2t_keep(NULL); u2_toast(tr("Default theme")); if(g_menu.root) wheel_build(&g_menu); }
static void rev_gone(lv_event_t *e){ if(lv_event_get_target_obj(e) == g_revb) g_revb = NULL; }
static void rev_del_cb(lv_anim_t *a){ lv_obj_delete_async((lv_obj_t *)a->var); }
void u2_menu_leave(void){ if(g_rev == 2){ g_rev = 0; g_revb = NULL; } }   /* any other screen: the button goes */
static void rev_drag(lv_event_t *e){
    lv_event_code_t c = lv_event_get_code(e); lv_obj_t *b = lv_event_get_target_obj(e); lv_indev_t *in = lv_indev_active(); if(!in) return; lv_point_t p; lv_indev_get_point(in, &p);
    if(c == LV_EVENT_PRESSED){ g_revx0 = p.x; g_revdx = 0; g_revdrag = 0; lv_anim_delete(b, rev_xy_cb); lv_anim_delete(b, rev_x_cb); }
    else if(c == LV_EVENT_PRESSING){ g_revdx = p.x - g_revx0; if(g_revdx < -S(6)) g_revdrag = 1; if(g_revdrag){ int dx = g_revdx < 0 ? g_revdx : 0; lv_obj_set_pos(b, S(88) + dx, S(76)); } }   /* follows the finger to the left */
    else if(c == LV_EVENT_RELEASED || c == LV_EVENT_PRESS_LOST){
        if(g_revdrag){ g_revdrag = 0; lv_anim_t a; lv_anim_init(&a); lv_anim_set_var(&a, b); lv_anim_set_exec_cb(&a, rev_x_cb);
            if(g_revdx < -S(40)){ g_rev = 0; g_revb = NULL; lv_anim_set_values(&a, lv_obj_get_x(b), -S(90)); lv_anim_set_duration(&a, 160); lv_anim_set_completed_cb(&a, rev_del_cb); }   /* flicked away: gone for good */
            else { lv_anim_set_values(&a, lv_obj_get_x(b), S(88)); lv_anim_set_duration(&a, 200); lv_anim_set_path_cb(&a, lv_anim_path_overshoot); g_revdl = lv_tick_get() + REV_MS; }
            lv_anim_start(&a); if(g_revdl) { if(g_rev == 2) rev_slide_out(b, 200 + REV_MS); } }
        else if(c == LV_EVENT_RELEASED) rev_tap(e);
    }
}
static void rev_make(lv_obj_t *root){
    if(g_rev != 2) return; if((int32_t)(g_revdl - lv_tick_get()) <= 0){ g_rev = 0; return; }   /* its time is up: a rebuild does not bring it back */
    int sv = g_nobind; g_nobind = 1;
    const lv_image_dsc_t *rsp = u2_sprite("revbtn", U2W_REVBTN);
    static lv_image_dsc_t dsc; dsc.header.magic = LV_IMAGE_HEADER_MAGIC; dsc.header.cf = LV_COLOR_FORMAT_ARGB8888; dsc.header.w = dsc.header.h = REVI_N; dsc.header.stride = REVI_N * 4; dsc.data = (const uint8_t *)revi_px; dsc.data_size = sizeof revi_px;
    lv_obj_t *b = lv_image_create(root); lv_image_set_src(b, rsp ? rsp : &dsc); lv_obj_set_pos(b, S(88), S(76)); lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE); g_revb = b;
    if(g_revnew){ g_revnew = 0; lv_obj_set_pos(b, -S(90), S(76) - S(178)); lv_anim_t a; lv_anim_init(&a); lv_anim_set_var(&a, b); lv_anim_set_exec_cb(&a, rev_xy_cb); lv_anim_set_values(&a, -S(90), S(88)); lv_anim_set_duration(&a, 300); lv_anim_set_delay(&a, 120); lv_anim_set_path_cb(&a, lv_anim_path_overshoot); lv_anim_start(&a); }   /* flies in from the upper left on a 45 degree line and overshoots a little */
    lv_obj_add_event_cb(b, rev_drag, LV_EVENT_ALL, NULL); lv_obj_add_event_cb(b, rev_gone, LV_EVENT_DELETE, NULL);
    rev_slide_out(b, (int32_t)(g_revdl - lv_tick_get()) - 240);   /* leaves when its time is up */   /* tap = back to default theme; swipe left = dismiss */
g_nobind = sv;
}
static void wheel_build(wheel_t *w){
    lv_obj_t *root = w->root; lv_anim_delete(w, wheel_anim_cb); if(w->menu) mw_gone(); lv_obj_clean(root); plain(root);
    lv_obj_set_size(root, 360, 360); lv_obj_set_pos(root, 0, 0);
    lv_obj_set_style_bg_color(root, theme_color_from_rgb(ground()), 0); lv_obj_set_style_bg_opa(root, LV_OPA_COVER, 0);
    ground_fx_s(root, w->sub ? "genres" : w->menu ? "menu" : "home");
    if((w->menu || w->sub) && D && D->now >= 0){ g_isl_menu = 1; u2_island(root, 1); g_isl_menu = 0; } else stat_row(root);   /* the menu carries the Now Playing island while something plays */
    if(w->sub) T_(root, w->sub, 22, 600, K_MUTE, LV_OPA_COVER, 0, 72, 500, 28, LV_TEXT_ALIGN_CENTER);
    w->hl = R_(root, 52, 235, 388, 66, 6, K_LIGHT, LV_OPA_COVER);
    { const u2_img_t *ns = w->menu ? u2_nine("menusel") : NULL;
      if(ns && g_tov && g_tov->ver >= 3){ /* a cutout theme: the picture is only the SHAPE of the selector; the gradient (a1 into a2, live) still fills it */
        lv_draw_buf_t *m = skin_nine_mask(w->hl, ns);
        if(m){ lv_obj_set_style_bitmap_mask_src(w->hl, (const lv_image_dsc_t *)m, 0); lv_obj_set_style_radius(w->hl, 0, 0); lv_obj_add_event_cb(w->hl, tip_free, LV_EVENT_DELETE, m); }
        ns = NULL; }
      if(ns){ g_nobind = 1; if(skin_nine_attach(w->hl, ns)) lv_obj_set_style_bg_opa(w->hl, LV_OPA_TRANSP, 0); g_nobind = 0; } }   /* a theme's own selector picture */
    { uint32_t a1 = u2r()->a1, a2 = u2r()->a2;   /* gradient fill: accent into main */
      int mr = (((a1 >> 16) & 255) + ((a2 >> 16) & 255)) / 2, mg = (((a1 >> 8) & 255) + ((a2 >> 8) & 255)) / 2, mb = ((a1 & 255) + (a2 & 255)) / 2; uint32_t mc = (uint32_t)(mr << 16 | mg << 8 | mb);
      g_wtc = cr_(mc, 0x101010) >= cr_(mc, 0xffffff) ? 0x101010 : 0xffffff;
      if(D && D->now >= 0){ lv_obj_set_style_bg_color(w->hl, C(a1), 0); lv_obj_set_style_bg_grad_color(w->hl, C(a2), 0); lv_obj_set_style_bg_grad_dir(w->hl, LV_GRAD_DIR_HOR, 0); u2_bind(w->hl, 2, 6, 7); }
      else g_wtc = 0x15161b; }
    if(w->n > WMAX) w->n = WMAX;
    for(int i = 0; i < w->n; i++){
        w->row[i] = R_(root, 0, 0, 388 * WS0, 58 * WS0, 0, 0, LV_OPA_TRANSP); w->rbg[i] = NULL;
        if(w->menu && !w->sub && u2_nine("menurow")){   /* the row's picture is its own layer, kept BELOW the selector (the label stays above it) */
            lv_obj_t *g = R_(root, 0, 0, 388 * WS0, 58 * WS0, 0, 0, LV_OPA_TRANSP);
            if(skin_box(g, "menurow")){ lv_obj_set_style_transform_pivot_x(g, 0, 0); lv_obj_set_style_transform_pivot_y(g, S(58 * WS0 / 2), 0); lv_obj_remove_flag(g, LV_OBJ_FLAG_CLICKABLE); w->rbg[i] = g; } else lv_obj_delete(g); }
        lv_obj_set_style_transform_pivot_x(w->row[i], 0, 0); lv_obj_set_style_transform_pivot_y(w->row[i], S(58 * WS0 / 2), 0);
        if(i == 0) lv_obj_add_event_cb(w->row[0], wheel_row_del, LV_EVENT_DELETE, w);
        w->lab[i] = T_(w->row[i], w->menu && !w->sub ? tr(w->items[i]) : w->items[i], 36 * WS0, 600, K_LIGHT, LV_OPA_COVER, 26 * WS0, 0, w->counts ? 290 : 340, 58 * WS0, LV_TEXT_ALIGN_LEFT);
        lv_obj_set_style_text_font(w->lab[i], FN(36 * WS0, 600), 0);
        lv_obj_set_pos(w->lab[i], S(26 * WS0), (S(58 * WS0) - lv_font_get_line_height(FN(36 * WS0, 600))) / 2);
        w->cnt[i] = NULL; w->ico[i] = NULL; w->icf[i] = NULL;
        if(w->menu && !strcmp(w->items[i], "Themes")) mw_make(w->row[i], w->lab[i], tr("Themes"), FN(37, 600), S(26 * WS0), (S(58 * WS0) - lv_font_get_line_height(FN(36 * WS0, 600))) / 2);
        if(w->menu && !strcmp(w->items[i], "Home")){   /* a glyph left of the label: the label moves over by its width */
            const float gx = 26 * WS0, gw = 24 / 0.72f, gap = 9;
            const float gy = ((S(58 * WS0) - 20) / 2 - 1.5f) / 0.72f;
            w->ico[i] = IC_(w->row[i], "home", U2W_HOME, gx, gy, K_LIGHT);
            w->icf[i] = IC_(w->row[i], "homef", U2W_HOMEF, gx, gy, K_LIGHT);
            lv_obj_set_pos(w->lab[i], S(gx + gw + gap), (S(58 * WS0) - lv_font_get_line_height(FN(36 * WS0, 600))) / 2);   /* the same y as every other label */
        }
        if(w->counts){ char b[12]; snprintf(b, sizeof b, "%d", w->counts[i]); w->cnt[i] = T_(w->row[i], b, 21 * WS0, 700, K_LIGHT, LV_OPA_COVER, 0, 0, 60, 30, LV_TEXT_ALIGN_RIGHT);
            lv_obj_set_style_text_opa(w->cnt[i], 200, 0);
            lv_obj_set_pos(w->cnt[i], S(388 * WS0) - S(26 * WS0) - S(60), (S(58 * WS0) - lv_font_get_line_height(FN(21 * WS0, 700))) / 2); }
    }
    { int at = (int)lv_obj_get_index(w->hl); for(int i = 0; i < w->n; i++) if(w->rbg[i]){ lv_obj_move_to_index(w->rbg[i], at); at++; } }   /* row pictures, then the selector over them, then the rows' text */
    sb_make(root, &w->sb);
    memset(w->dot, 0, sizeof w->dot);
    if(w->menu && w->n <= 8){   /* the menu shows dots (accent = current) instead of the rim arc; the rim stays a scrub handle */
        lv_obj_add_flag(w->sb.trk, LV_OBJ_FLAG_HIDDEN); lv_obj_add_flag(w->sb.thm, LV_OBJ_FLAG_HIDDEN);
        float y0 = (180.f - (w->n - 1) * 6.5f) / 0.72f;
        g_nobind = 1; for(int i = 0; i < w->n; i++) { int big = (w->menu && i == 4); float d = big ? 13.f : 9.f; w->dot[i] = R_(root, 478 - (d - 9.f) / 2, y0 + i * 18.f - (d - 9.f) / 2, d, d, -1, u2r()->line, LV_OPA_COVER); } g_nobind = 0;
    }
    { lv_obj_t *z = sb_zone(root, NULL); lv_obj_remove_event_cb(z, sbz_ev); lv_obj_add_event_cb(z, wheel_sbz, LV_EVENT_ALL, w); }
    wheel_layout(w);
    u2_mini(root);   /* the Now Playing pill stays on the genre list too */
    if(w->menu) rev_make(root);
    lv_obj_add_flag(root, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_event_cb_with_user_data(root, wheel_ev, w);   /* a refresh rebuilds in place: never stack handlers */
    lv_obj_add_event_cb(root, wheel_ev, LV_EVENT_ALL, w);
}
void u2_menu_refresh(void){ if(g_menu.root) wheel_build(&g_menu); }
void u2_menu_test_rev(void){ rev_arm(); rev_enter(); }   /* the simulator: as if a theme had just been kept */
void u2_menu_home(int from_now){ g_menu.md.v = from_now ? 2 : 1; rev_enter(); }   /* the menu opens on Home, or on Now Playing when it was opened from there */
void u2_menu_create(lv_obj_t *root){ g_menu = (wheel_t){ .root = root, .n = 7, .items = MENU, .menu = 1 }; g_menu.md.v = 1; wheel_build(&g_menu); }
void u2_genres_create(lv_obj_t *root){
    static const char *names[WMAX]; static int counts[WMAX];
    int n = D ? D->n_genres : 0; if(n > WMAX) n = WMAX;
    for(int i = 0; i < n; i++){ names[i] = D->genres[i]; counts[i] = D->genre_counts[i]; }
    g_gen = (wheel_t){ .root = root, .n = n, .items = names, .counts = counts, .sub = "Genres" };
    if(n < 1){ plain(root); root_bg(root, K_BG); stat_row(root); T_(root, tr("No genres"), 26, 600, K_MUTE, LV_OPA_COVER, 50, 220, 400, 40, LV_TEXT_ALIGN_CENTER); return; }
    wheel_build(&g_gen);
}

/* ---- music hub: tabs + cover-flow / artists / songs ----------------------------------------------------------- */
static lv_obj_t *g_hroot;
static int g_tab;
int u2_hub_albums(void){ return g_tab == 0; }
int u2_hub_songs(void){ return g_tab == 3; }
int u2_hub_tab(void){ return g_tab; }
static drag_t g_fd = { 0, 0, 0, 0, 0 };
static lv_obj_t *g_fcv, *g_ft, *g_fa;
static int g_fshown = -1;
#define FW 360
#define FH 174   /* the centred cover is ~166 px tall: a shorter canvas cut its bottom off */
static uint32_t g_fbuf[FW * FH];
static void hub_build(void);
static void hub_async(void *p){ (void)p; hub_build(); }
static void tab_cb(lv_event_t *e){ g_tab = (int)(intptr_t)lv_event_get_user_data(e); g_tabpulse = g_tab; lv_async_call(hub_async, NULL); }
void u2_hub_set_tab(int tab){ g_tab = tab; }
void u2_hub_reset(void){ g_fd.v = 0;   /* the sub-menu you left (Albums / Artists / Songs) is kept; the pages inside it start fresh */
    g_fd.v0 = 0; g_fshown = -1; }   /* opening Music from the menu always starts at the top of Albums */

/* cover-flow: each cover is a card turned about the vertical axis (rotateY -62 deg, scale .8 at one step) in a 800px
 * perspective, exactly the prototype's transform. Drawn column by column into a 360x158 canvas, far to near. */
#define NTEX 8
static struct { const char *g; int miss; uint32_t px[100 * 100]; } g_tex[NTEX];
static int g_texn;
static const uint32_t *tex_for(const char *g){
    for(int i = 0; i < NTEX; i++) if(g_tex[i].g == g && g){
        if(g_tex[i].miss && cover_ready(g)){ g_cov_miss = 0; grad_raster(g, g_tex[i].px, 100, 100, 0); g_tex[i].miss = g_cov_miss; }
        return g_tex[i].px;
    }
    int slot = g_texn++ % NTEX; g_tex[slot].g = g;
    g_cov_miss = 0; grad_raster(g ? g : "linear-gradient(135deg,#444444,#222222)", g_tex[slot].px, 100, 100, 0); g_tex[slot].miss = g_cov_miss;
    return g_tex[slot].px;
}
/* slot 0 of the album flow is "Random album": a gradient card with a pixel question mark. Albums are slots 1..n. */
extern const uint32_t u2_rndart[100 * 100];
static const uint32_t *rnd_tex(void){   /* a theme's own Random card picture (100x100), else the stock one */
    static uint32_t buf[100 * 100]; static const void *got; const lv_image_dsc_t *d = u2_sprite("rndart", 100);
    if(d && d->header.cf == LV_COLOR_FORMAT_ARGB8888 && d->header.w == 100 && d->header.h == 100 && d->data){
        if(got != d->data){ for(int y = 0; y < 100; y++) for(int x = 0; x < 100; x++) buf[y * 100 + x] = *(const uint32_t *)((const uint8_t *)d->data + (size_t)y * d->header.stride + x * 4) | 0xff000000u; got = d->data; }
        return buf; }
    got = NULL; return u2_rndart; }
/* the Random card takes its page colours from its own art (the navy of the shuffle card) */
static const char *rnd_cur(void){ return "linear-gradient(135deg,#2a4a86,#1d3566)"; }
#define FN_N() (D ? D->n_albums + 1 : 0)   /* flow slots: Random + every album */
static void flow_draw(float v){
    memset(g_fbuf, 0, sizeof g_fbuf);
    int n = FN_N(); if(n < 2) return;
    int idx[16], cnt = 0;
    for(int i = 0; i < n && cnt < 16; i++) if(fabsf(i - v) < 3.2f) idx[cnt++] = i;
    for(int a = 0; a < cnt; a++) for(int b = a + 1; b < cnt; b++) if(fabsf(idx[b] - v) > fabsf(idx[a] - v)){ int t = idx[a]; idx[a] = idx[b]; idx[b] = t; }
    const float P = 800;
    for(int k = 0; k < cnt; k++){
        int i = idx[k]; float d = i - v, ad = fabsf(d), sg = d < 0 ? -1 : 1, m = fminf(ad, 1);
        float tx = sg * (m * 125 + fmaxf(ad - 1, 0) * 55), rot = -62 * fmaxf(-1, fminf(1, d)), s = 1 - .2f * m, pk = .10f * fmaxf(0, 1 - ad * 1.3f); s *= 1 + pk; float sh = s;   /* the centred cover is a touch larger */
        float opa = fminf(1, fmaxf(0, 1 - (ad - 2.2f) * .9f)); if(opa <= 0) continue;
        float th = rot * 3.14159265f / 180, c = cosf(th), sn = sinf(th);
        float xs[2], wl[2], kf[2];
        for(int e = 0; e < 2; e++){
            float xl = (e ? 105 : -105) * s, x1 = tx + xl * c, z1 = -xl * sn;
            wl[e] = P - z1; kf[e] = P / wl[e]; xs[e] = (250 + x1 * kf[e]) * 0.72f;
        }
        float sl = xs[0], sr = xs[1]; if(sr < sl){ float t = sl; sl = sr; sr = t; float tw = wl[0]; wl[0] = wl[1]; wl[1] = tw; float tk = kf[0]; kf[0] = kf[1]; kf[1] = tk; }
        const uint32_t *tx_ = i == 0 ? rnd_tex() : tex_for(D->albums[i - 1].g);
        int x0 = (int)ceilf(sl), x1 = (int)floorf(sr); if(x0 < 0) x0 = 0; if(x1 > FW - 1) x1 = FW - 1;
        float il = 1 / wl[0], ir = 1 / wl[1], cy = 247 * 0.72f - 91;
        int front = ad < .001f;
        for(int x = x0; x <= x1; x++){
            float t = (x + .5f - sl) / (sr - sl), iz = il + (ir - il) * t, u = ir * t / iz;
            if(!(sr > sl)) continue;
            float hh = 210 * sh * P * iz * 0.72f, y0f = cy - hh / 2;
            int ya = (int)lrintf(y0f), yb = (int)lrintf(y0f + hh); if(ya < 0) ya = 0; if(yb > FH) yb = FH;
            int txi = (int)(u * 100); if(txi < 0) txi = 0; if(txi > 99) txi = 99;
            for(int y = ya; y < yb; y++){
                int tyi = (int)(((y - y0f) / hh) * 100); if(tyi < 0) tyi = 0; if(tyi > 99) tyi = 99;
                uint32_t pxv = tx_[tyi * 100 + txi];
                if(opa < 1){ uint32_t dst = g_fbuf[y * FW + x]; float a = opa; int r = (int)(((pxv >> 16) & 255) * a + ((dst >> 16) & 255) * (1 - a)), g = (int)(((pxv >> 8) & 255) * a + ((dst >> 8) & 255) * (1 - a)), b = (int)((pxv & 255) * a + (dst & 255) * (1 - a)); pxv = 0xff000000u | (uint32_t)(r << 16 | g << 8 | b); }
                g_fbuf[y * FW + x] = pxv;
            }
        }
        (void)front;
    }
}
static void ft_rise_exec(void *o, int32_t v){   /* v 0..255: the artist line climbs into place while it fades up */
    lv_obj_set_style_translate_y((lv_obj_t *)o, S(14) * (255 - v) / 255, 0); lv_obj_set_style_text_opa((lv_obj_t *)o, (lv_opa_t)(60 + (255 - 60) * v / 255), 0);
}
/* "Random album" on the Random card: one label per letter, each riding a sine offset a little behind its neighbour, so a faint wave runs through the title */
static lv_obj_t *g_wbox, *g_wl[24]; static int g_wn; static lv_timer_t *g_wtm;
static void wave_gone(void){ g_wbox = NULL; g_wn = 0; if(g_wtm){ lv_timer_delete(g_wtm); g_wtm = NULL; } }
/* the box dies with its screen (a hub rebuild, a screen change): the pointer must not outlive it */
static void wbox_del(lv_event_t *e){ if(g_wbox == lv_event_get_target(e)) wave_gone(); }
static void wave_cb(lv_timer_t *t){
    if(!g_wbox || !g_fcv){ lv_timer_delete(t); g_wtm = NULL; g_wbox = NULL; g_wn = 0; return; }
    float tm = lv_tick_get() / 1000.f;
    for(int i = 0; i < g_wn; i++) if(g_wl[i]) lv_obj_set_style_translate_y(g_wl[i], (int)lrintf(S(3.2f) * sinf(tm * 3.1f + i * .62f)), 0);
}
static void wave_show(int on, const char *txt, const lv_font_t *f){
    if(g_wbox){ lv_obj_delete(g_wbox); wave_gone(); }
    if(!on || !g_ft){ if(g_ft) lv_obj_remove_flag(g_ft, LV_OBJ_FLAG_HIDDEN); return; }
    lv_obj_add_flag(g_ft, LV_OBJ_FLAG_HIDDEN);
    int of[24], ln[24], n = u8_split(txt, of, ln, 24);
    int w[24], tot = 0; for(int i = 0; i < n; i++){ w[i] = lv_text_get_width(txt + of[i], ln[i], f, 0); tot += w[i]; }
    g_wbox = lv_obj_create(lv_obj_get_parent(g_ft)); lv_obj_remove_style_all(g_wbox); lv_obj_remove_flag(g_wbox, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(g_wbox, 360, lv_font_get_line_height(f) + S(12)); lv_obj_set_pos(g_wbox, 0, S(363) + (S(62) - lv_font_get_line_height(f)) / 2 - S(6));
    lv_obj_add_event_cb(g_wbox, wbox_del, LV_EVENT_DELETE, NULL);
    lv_color_t col = lv_obj_get_style_text_color(g_ft, 0); int x = (360 - tot) / 2; g_wn = n;
    for(int i = 0; i < n; i++){
        char c[8] = { 0 }; memcpy(c, txt + of[i], ln[i]); lv_obj_t *l = lv_label_create(g_wbox); g_wl[i] = l; lv_label_set_text(l, c);
        lv_obj_set_style_text_font(l, f, 0); lv_obj_set_style_text_color(l, col, 0); lv_obj_set_pos(l, x, S(6)); x += w[i];
    }
    g_wtm = lv_timer_create(wave_cb, 33, NULL); vt_dark(g_wtm);
}
static void flow_layout(void);
static void flow_labels(int r){
    if(r == g_fshown || !D || r < 0 || r > D->n_albums) return;
    int first = g_fshown < 0; g_fshown = r;
    const char *nm = r == 0 ? tr("Random album") : D->albums[r - 1].name, *ar = r == 0 ? tr("Surprise Me!") : D->albums[r - 1].artist;
    if(!nm) return;
    float css = 46;
    for(; css > 24; css -= 2){ const lv_font_t *f = FN(css, 700); if(lv_text_get_width(nm, strlen(nm), f, 0) <= 244) break; }
    const lv_font_t *tf = FN(css, 700);
    lv_label_set_long_mode(g_ft, LV_LABEL_LONG_DOT); lv_obj_set_width(g_ft, 250);
    lv_label_set_text(g_ft, nm); lv_obj_set_style_text_font(g_ft, tf, 0); lv_obj_set_height(g_ft, lv_font_get_line_height(tf));
    lv_obj_set_pos(g_ft, 55, S(363) + (S(62) - lv_font_get_line_height(tf)) / 2);
    wave_show(r == 0, nm, tf);
    lv_label_set_long_mode(g_fa, LV_LABEL_LONG_DOT); lv_obj_set_width(g_fa, 230); lv_obj_set_x(g_fa, 65);
    lv_label_set_text(g_fa, ar ? ar : ""); lv_obj_set_height(g_fa, lv_font_get_line_height(lv_obj_get_style_text_font(g_fa, 0)));
    lv_anim_delete(g_fa, ft_rise_exec);
    if(first || u2_saver()){ lv_obj_set_style_translate_y(g_fa, 0, 0); lv_obj_set_style_text_opa(g_fa, LV_OPA_COVER, 0); return; }   /* battery saver: the artist line just changes, it does not fade and rise */
    lv_anim_t a; lv_anim_init(&a); lv_anim_set_var(&a, g_fa); lv_anim_set_exec_cb(&a, ft_rise_exec); lv_anim_set_values(&a, 0, 255);
    lv_anim_set_duration(&a, 240); lv_anim_set_path_cb(&a, lv_anim_path_ease_out); lv_anim_start(&a);
}
static void flow_anim_cb(void *o, int32_t val);
static void fcv_del(lv_event_t *e){ if(g_fcv == lv_event_get_target(e)){ lv_anim_delete(&g_fd, flow_anim_cb); g_fcv = NULL; wave_gone(); } }
static void flow_layout(void){
    if(!g_fcv || !g_ft || !g_fa) return;
    flow_draw(g_fd.v); lv_obj_invalidate(g_fcv);
    int r = (int)lrintf(g_fd.v); if(D && r > D->n_albums) r = D->n_albums; if(r < 0) r = 0;
    { static int lc = -1; if(r != lc){ lc = r; if(u2_theme_page(3)) u2_theme_tick(); } }   /* the centred album's art is where the colours come from */
    flow_labels(r);
}
static void flow_anim_cb(void *o, int32_t val){ (void)o; g_fd.v = val / 1000.f; flow_layout(); }
static void flow_snap(float to){
    lv_anim_t a; lv_anim_init(&a); lv_anim_set_var(&a, &g_fd); lv_anim_set_exec_cb(&a, flow_anim_cb);
    lv_anim_set_values(&a, (int)(g_fd.v * 1000), (int)(to * 1000)); lv_anim_set_duration(&a, 240); lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    lv_anim_start(&a);
}
static void uq_wipe(void);
static void flow_open(int r){   /* slot 0 plays a random album; the others open their page */
    if(r == 0){ if(D && D->n_albums > 0 && A && A->play_album){ uq_wipe(); A->play_album(rand() % D->n_albums, 0); if(A->open_np) A->open_np(); } }
    else if(A && A->open_album) A->open_album(r - 1);
}
static float g_fvel, g_fpk; static uint32_t g_flt, g_fpkt, g_fmt; static float g_flv; static int g_fskip;   /* g_fpk/g_fpkt: the fastest recent speed and when; g_fmt: when the finger last moved; g_fskip: this press began at the left edge (a back swipe) */   /* the finger's speed in albums per second, and when/where it was last sampled */
static void flow_ev(lv_event_t *e){
    lv_event_code_t c = lv_event_get_code(e); lv_indev_t *in = lv_indev_active(); if(!in) return;
    lv_point_t p; lv_indev_get_point(in, &p); int n = FN_N();
    if(c == LV_EVENT_PRESSED){ g_fskip = p.x < S(44); if(g_fskip) return;   /* a drag from the left edge is the back gesture: the albums stay where they are */
        lv_anim_delete(&g_fd, flow_anim_cb); g_fpk = 0; g_fpkt = 0; g_fmt = lv_tick_get(); g_fd.sx = p.x; g_fd.sy = p.y; g_fd.v0 = g_fd.v; g_fd.moved = 0; g_fvel = 0; g_flt = lv_tick_get(); g_flv = g_fd.v; }
    else if(g_fskip){ if(c == LV_EVENT_RELEASED || c == LV_EVENT_PRESS_LOST) g_fskip = 0; return; }
    else if(c == LV_EVENT_PRESSING){
        float dx = (p.x - g_fd.sx) / 0.72f; if(fabsf(dx) > 10 && !g_fd.moved && mouse_claim(M_FLOW, &g_fd)) g_fd.moved = 1;
        if(g_fd.moved){ g_fd.v = fminf(n - 1 + .3f, fmaxf(-.3f, g_fd.v0 - dx / 120.f)); flow_layout();
            uint32_t now = lv_tick_get(), dt = now - g_flt; if(dt >= 12){ float inst = (g_fd.v - g_flv) * 1000.f / dt; g_fvel = g_fvel * .6f + inst * .4f; g_flt = now; g_flv = g_fd.v; if(fabsf(inst) > .5f) g_fmt = now; if(fabsf(g_fvel) >= fabsf(g_fpk) || now - g_fpkt > 220){ g_fpk = g_fvel; g_fpkt = now; } } }
    } else if(c == LV_EVENT_PRESS_LOST){ mouse_release(M_FLOW, &g_fd);
    } else if(c == LV_EVENT_RELEASED){ mouse_release(M_FLOW, &g_fd);
        if(g_fd.moved){
            uint32_t nw = lv_tick_get(), idle = nw - g_fmt; float vel = idle > 260 ? 0.f : g_fvel;   /* a finger that really stopped before lifting does not fling (a slow frame is forgiven) */
            if(idle <= 260 && g_fpk != 0.f && nw - g_fpkt < 260 && ((vel > 0) != (g_fpk > 0) || fabsf(vel) < .5f * fabsf(g_fpk)) && fabsf(g_fpk) > 6.f) vel = g_fpk * .8f;   /* the hand eased off or curled back at the last moment: it still goes the way it was going */
            const float tau = .42f; float reach = vel * tau;           /* how far it would coast: slow drags stay under half an album, so they still land one by one */
            if(fabsf(vel) < 5.5f || fabsf(reach) < 1.f){ flow_snap(fminf(n - 1, fmaxf(0, roundf(g_fd.v)))); return; }
            reach = (vel > 0 ? 1.f : -1.f) * (fabsf(vel) - 4.5f) * tau * 1.4f;
            { float fast = (fabsf(vel) - 12.f) / 14.f; if(fast > 0.f){ if(fast > 1.f) fast = 1.f; float pct = fast * fast * .12f * n; if(fabsf(pct) > fabsf(reach)) reach = (vel > 0 ? 1.f : -1.f) * pct; } }   /* the faster the swipe, the more of the whole collection it crosses (up to 12%), so 200 or 2000 albums take about as long to cross */
            float to = fminf(n - 1, fmaxf(0, roundf(g_fd.v + reach))); float dist = fabsf(to - g_fd.v);
            lv_anim_t a; lv_anim_init(&a); lv_anim_set_var(&a, &g_fd); lv_anim_set_exec_cb(&a, flow_anim_cb);
            lv_anim_set_values(&a, (int)(g_fd.v * 1000), (int)(to * 1000)); lv_anim_set_duration(&a, (uint32_t)fminf(dist > 40.f ? 2000.f : 1400.f, 320.f + 150.f * sqrtf(dist))); lv_anim_set_path_cb(&a, lv_anim_path_ease_out); lv_anim_start(&a);   /* friction: fast at first, then settling onto an album */
            return; }
        float xc = p.x / 0.72f, yc = p.y / 0.72f; int r = (int)lrintf(g_fd.v);
        if(yc > 126 && yc < 346){
            if(fabsf(xc - 250) < 105) flow_open(r);
            else { float tgt = xc > 250 ? r + 1 : r - 1; if(tgt >= 0 && tgt < n) flow_snap(tgt); }
        } else if(yc >= 346 && yc < 425) flow_open(r);
        else if(yc >= 425 && yc < 470 && A && A->open_artist && D && r >= 1 && r <= D->n_albums){
            { int ai_ = art_for_credit(D->albums[r - 1].artist); if(ai_ >= 0) A->open_artist(ai_); }
        }
    }
}
static void artist_tap(lv_event_t *e){ int i = (int)(intptr_t)lv_event_get_user_data(e); if(A && A->open_artist) A->open_artist(i); }
static void song_tap(lv_event_t *e){ int i = (int)(intptr_t)lv_event_get_user_data(e); if(A && A->play_song) A->play_song(i); }
static void album_tap(lv_event_t *e){ int i = (int)(intptr_t)lv_event_get_user_data(e); if(A && A->open_album) A->open_album(i); }

static int g_nogsb;   /* a page that draws its own scroll marker (Settings: dots) asks scroller() not to attach the arch */
static lv_obj_t *scroller(lv_obj_t *root, float y, float h, lv_dir_t dir){
    lv_obj_t *c = lv_obj_create(root); lv_obj_remove_style_all(c);
    lv_obj_set_pos(c, 0, S(y)); lv_obj_set_size(c, 360, S(y + h) - S(y));
    lv_obj_set_scroll_dir(c, dir); lv_obj_set_scrollbar_mode(c, LV_SCROLLBAR_MODE_OFF);
    lv_obj_add_flag(c, LV_OBJ_FLAG_SCROLL_MOMENTUM);
    lv_obj_add_flag(c, LV_OBJ_FLAG_CLICKABLE);
    if(h >= 380 && !g_nogsb) gsb_attach(root, c);   /* long pages (genre songs, album, artist, queue) get the rim thumb + handle */
    return c;
}
/* the prototype's list mask: rows fade into the background over the top 46 / bottom 76 css px, in proportion to how far the list has scrolled */
typedef struct { lv_obj_t *t, *b; uint32_t bg; float top; } fade_t;   /* top: where the top fade starts (css) */
static lv_obj_t *fade_strip(lv_obj_t *root, uint32_t bg, int up){
    lv_obj_t *o = lv_obj_create(root); lv_obj_remove_style_all(o); lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_grad_dsc_t *g = &g_fg[up]; g->dir = LV_GRAD_DIR_VER; g->stops_count = 2;
    g->stops[0] = (lv_gradient_stop_t){ .color = C(bg), .opa = up ? 255 : 0, .frac = 0 };
    g->stops[1] = (lv_gradient_stop_t){ .color = C(bg), .opa = up ? 0 : 255, .frac = 255 };
    lv_obj_set_style_bg_color(o, C(bg), 0); lv_obj_set_style_bg_grad(o, g, 0); lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
    if(bg == g_cur.bg) u2_bind(o, 8, 0, 0);   /* the fade is the ground's colour: it eases with the ground when the song changes, not a song behind */
    return o;
}
static void fade_make(lv_obj_t *root, fade_t *f, uint32_t bg){ f->bg = bg; f->top = 126; f->t = fade_strip(root, bg, 1); f->b = fade_strip(root, bg, 0); }
static void fade_set(fade_t *f, float v_css, float max_css){
    float ft = fminf(46.f, fmaxf(0.f, v_css * 1.5f)), fb = fminf(76.f, fmaxf(0.f, (max_css - v_css) * 1.5f));
    if(f->t){ if(ft < 1) lv_obj_add_flag(f->t, LV_OBJ_FLAG_HIDDEN); else { lv_obj_remove_flag(f->t, LV_OBJ_FLAG_HIDDEN); lv_obj_set_pos(f->t, 0, S(f->top)); lv_obj_set_size(f->t, 360, S(f->top + ft) - S(f->top)); } }
    if(f->b){ if(fb < 1) lv_obj_add_flag(f->b, LV_OBJ_FLAG_HIDDEN); else { lv_obj_remove_flag(f->b, LV_OBJ_FLAG_HIDDEN); lv_obj_set_pos(f->b, 0, S(446 - fb)); lv_obj_set_size(f->b, 360, S(446) - S(446 - fb)); } }
}
/* the row nearest the middle of a vertical list swells a little (an image, so a cheap transform): scale follows scroll position continuously */
static void grow_img(lv_obj_t *im, int cy_px){
    int d = abs(cy_px - 180); int sc = 256 + (d >= 110 ? 0 : (110 - d) * 40 / 110);   /* +16% at the centre */
    if(lv_obj_get_style_transform_scale_x(im, 0) == sc) return;   /* unchanged (most rows, most frames): no style change, no repaint */
    if(lv_obj_get_style_transform_pivot_x(im, 0) != lv_obj_get_width(im) / 2){ lv_obj_set_style_transform_pivot_x(im, lv_obj_get_width(im) / 2, 0); lv_obj_set_style_transform_pivot_y(im, lv_obj_get_height(im) / 2, 0); }
    lv_obj_set_style_transform_scale(im, sc, 0);
}
static lv_obj_t *g_apf[256];
static sb_t g_asb; static lv_obj_t *g_asc; static fade_t g_afd; static float g_aview = .5f;
static int g_an, g_agen;   /* the rows the A-Z circle list holds, and which list it is (0 artists, 1 genres) */
static struct { int on; float t, c, w, z, ac, v, u, rawp, travel, frac, lastraw; uint32_t lastms, pms; int mx, L; int lst[27], lend[27]; float tko, lbo[27]; float H, te, fx, fy, tang[40], eang[2]; int cil_l, tn, trin[40], tlen[40], thh, ecx[2], ecy[2]; float tu[40], pxs, pys, pvx, pvy, ffx, ffy, fvx, fvy; uint32_t pt; lv_timer_t *ptm; float mku, mkae, cum; lv_obj_t *sc; sb_t *sb; int n, rh, hh; float vh, view; const char *(*title)(int); uint32_t mkt0; int side, big; float pk, sp, pnk; uint32_t spt; lv_obj_t *cnt, *mkl2; lv_obj_t *mk, *mkd, *mkc, *mkl, *ln2, *shd; lv_point_precise_t lp2[2]; float thx, thy; lv_obj_t *dot, *ln, *pill, *pl, *lab[27], *tk[40], *en[2], *tkc, *cir, *cil; lv_point_precise_t lp[2], tp[40][2]; } g_rg;
static const char *alist_name(int i){ return g_agen ? D->genres[i] : D->artists[i].name; }
static void asc_scroll(lv_event_t *e){
    (void)e; lv_obj_t *c = g_asc; int total = (int)lv_obj_get_scroll_bottom(c) + (int)lv_obj_get_scroll_y(c);
    if(total < 1) total = 1;
    int ringing = g_rg.on && g_rg.sc == c;   /* the ring draws its own thumb */
    if(!ringing) sb_set(&g_asb, (float)lv_obj_get_scroll_y(c) / total, g_aview);
    { int sy = (int)lv_obj_get_scroll_y(c), n = D ? (g_an < 256 ? g_an : 256) : 0;
      for(int i = 0; i < n; i++) if(g_apf[i]) grow_img(g_apf[i], (int)lrintf(S(134 + i * 100 - 126 + 39) + lv_obj_get_y(c) - sy));
      int top = (int)lrintf(sy / 0.72f / 100.f + .5f); if(D && top >= g_an) top = g_an - 1; if(top < 0) top = 0;
      if(D && g_an && !ringing){ char l[2]; letter_of(alist_name(top), l); bub_show(&g_asb, (float)sy / total, l); } }
    fade_set(&g_afd, lv_obj_get_scroll_y(c) / 0.72f, total / 0.72f);
}
static void artist_pop(lv_event_t *e){ lv_obj_t *o = lv_event_get_current_target(e); if(o) pulse(o, 8); }
static void genres_ring(lv_obj_t *root, lv_obj_t *sc, lv_obj_t *zone);
static lv_obj_t *g_alz_sc; static int g_alz_next;
static void artist_row(lv_obj_t *sc, int i){
    const u2_artist *a = &D->artists[i]; float y = 134 + i * 100 - 126;
    lv_obj_t *row = R_(sc, 0, y - 8, 500, 100, 0, 0, LV_OPA_TRANSP);   /* art and labels live inside the row so the whole row pops on tap */
    g_apf[i < 256 ? i : 255] = ART_K(AK_ARTIST, row, a->g, 47, 8, 78, 78, -1);   /* round, on this page only */
    T_(row, a->name, 30, 700, 0xffffff, LV_OPA_COVER, 139, 15, 292, 36, LV_TEXT_ALIGN_LEFT);
    char s[80], c1[32], c2[32]; snprintf(s, sizeof s, "%s \xE2\x80\xA2 %s", u2cnt(c1, sizeof c1, a->n_albums, "%d album", "%d albums"), u2cnt(c2, sizeof c2, a->n_songs, "%d song", "%d songs"));
    T_(row, s, 22, 500, K_MUTE, LV_OPA_COVER, 139, 51, 292, 28, LV_TEXT_ALIGN_LEFT);
    hit(row, artist_tap, (void *)(intptr_t)i); lv_obj_add_event_cb(row, artist_pop, LV_EVENT_CLICKED, NULL);
}
static void artists_stage(lv_timer_t *tm){   /* the rest of the artists arrive a few at a time, so opening Library never freezes */
    if(!g_asc || g_asc != g_alz_sc || !lv_obj_is_valid(g_asc) || g_alz_next >= D->n_artists){ lv_timer_delete(tm); return; }
    uint32_t t0 = lv_tick_get(); while(g_alz_next < D->n_artists && lv_tick_get() - t0 < 8) artist_row(g_asc, g_alz_next++);
    asc_scroll(NULL);
}
static void artists_build(lv_obj_t *root){
    g_an = D->n_artists; g_agen = 0;
    lv_obj_t *sc = scroller(root, 126, 320, LV_DIR_VER); g_asc = sc; memset(g_apf, 0, sizeof g_apf); fade_make(root, &g_afd, u2r()->bg);
    g_alz_sc = sc; g_alz_next = 0; for(; g_alz_next < D->n_artists && g_alz_next < 8; g_alz_next++) artist_row(sc, g_alz_next);
    if(g_alz_next < D->n_artists) lv_timer_create(artists_stage, 20, NULL);
    R_(sc, 0, 134 + D->n_artists * 100 - 126 + 110, 4, 4, 0, 0, LV_OPA_TRANSP);
    g_aview = fmaxf(.1f, fminf(1.f, 320.f / fmaxf(320.f, D->n_artists * 100.f)));   /* the prototype's thumb length: view 320 / list height */
    sb_make(root, &g_asb); sb_set(&g_asb, 0, g_aview); { lv_obj_t *za = sb_zone(root, sc); genres_ring(root, sc, za); }
    lv_obj_add_event_cb(sc, asc_scroll, LV_EVENT_SCROLL, NULL); asc_scroll(NULL);
}
static uint32_t sc_hash_name(const char *t){ uint32_t h = 2166136261u; for(; t && *t; t++){ h ^= (uint8_t)*t; h *= 16777619u; } return h; }
static uint32_t hue_rgb(int hue, float sa, float v){
    float h = (float)(hue % 360), c = v * sa, x = c * (1 - fabsf(fmodf(h / 60.f, 2) - 1)), m = v - c, r = 0, g = 0, bl = 0;
    if(h < 60){ r = c; g = x; } else if(h < 120){ r = x; g = c; } else if(h < 180){ g = c; bl = x; } else if(h < 240){ g = x; bl = c; } else if(h < 300){ r = x; bl = c; } else { r = c; bl = x; }
    return ((uint32_t)((r + m) * 255) << 16) | ((uint32_t)((g + m) * 255) << 8) | (uint32_t)((bl + m) * 255);
}
/* Genres tab: the same A-Z circle list as Artists, one round colour badge per genre (a colour from its name) with the first letter on it */
static void genre_tap(lv_event_t *e){ int i = (int)(intptr_t)lv_event_get_user_data(e); if(A && A->open_genre) A->open_genre(i); }
static void genres_build(lv_obj_t *root){
    static char gg[256][48]; g_an = D->n_genres < 256 ? D->n_genres : 256; g_agen = 1;
    lv_obj_t *sc = scroller(root, 126, 320, LV_DIR_VER); g_asc = sc; memset(g_apf, 0, sizeof g_apf); fade_make(root, &g_afd, u2r()->bg);
    for(int i = 0; i < g_an; i++){
        float y = 134 + i * 100 - 126; uint32_t h = sc_hash_name(D->genres[i]); int h1 = (int)(h % 360), h2 = (h1 + 40) % 360;
        snprintf(gg[i], sizeof gg[i], "linear-gradient(135deg,#%06x,#%06x)", hue_rgb(h1, .62f, .70f), hue_rgb(h2, .70f, .42f));
        lv_obj_t *row = R_(sc, 0, y - 8, 500, 100, 0, 0, LV_OPA_TRANSP);
        g_apf[i] = ART_K(AK_ARTIST, row, gg[i], 47, 8, 78, 78, -1);
        char l[2]; letter_of(D->genres[i], l); T_(row, l, 34, 700, 0xffffff, LV_OPA_COVER, 47, 28, 78, 40, LV_TEXT_ALIGN_CENTER);
        T_(row, D->genres[i], 30, 700, 0xffffff, LV_OPA_COVER, 139, 15, 292, 36, LV_TEXT_ALIGN_LEFT);
        char sx[32]; u2cnt(sx, sizeof sx, D->genre_counts[i], "%d song", "%d songs");
        T_(row, sx, 22, 500, K_MUTE, LV_OPA_COVER, 139, 51, 292, 28, LV_TEXT_ALIGN_LEFT);
        hit(row, genre_tap, (void *)(intptr_t)i); lv_obj_add_event_cb(row, artist_pop, LV_EVENT_CLICKED, NULL);
    }
    R_(sc, 0, 134 + g_an * 100 - 126 + 110, 4, 4, 0, 0, LV_OPA_TRANSP);
    g_aview = fmaxf(.1f, fminf(1.f, 320.f / fmaxf(320.f, g_an * 100.f)));
    sb_make(root, &g_asb); sb_set(&g_asb, 0, g_aview); { lv_obj_t *zg = sb_zone(root, sc); genres_ring(root, sc, zg); }
    lv_obj_add_event_cb(sc, asc_scroll, LV_EVENT_SCROLL, NULL); asc_scroll(NULL);
}
/* the dial can hold ~450 tiles of ~7 objects each: only the columns near the viewport exist, the rest are built as they scroll into reach */
#define DIAL_MAX 1024
static lv_obj_t *g_dtile[DIAL_MAX]; static lv_obj_t *g_dsc; static int g_dn_;
static void dtile_del(lv_event_t *e){ int i = (int)(intptr_t)lv_event_get_user_data(e); if(i >= 0 && i < DIAL_MAX && g_dtile[i] == lv_event_get_target(e)) g_dtile[i] = NULL; }
/* a speed-dial tile adds straight to the queue (the stock player plays it at once when nothing is playing) */
static void uq_wipe(void){ if(A && A->ql_clear){ A->ql_clear(1); return; } if(A && A->uq_n && A->uq_remove) for(int k = 0; k < 128 && A->uq_n() > 0; k++) A->uq_remove(0); }
static void dial_song_tap(lv_event_t *e){ int i = (int)(intptr_t)lv_event_get_user_data(e); if(A && A->play_song){ uq_wipe(); A->play_song(i); u2_toast(tr("Playing")); } }
static void dial_album_tap(lv_event_t *e){ int i = (int)(intptr_t)lv_event_get_user_data(e); if(A && A->play_album){ uq_wipe(); A->play_album(i, 0); u2_toast(tr("Playing album")); } }
static void dial_tile(lv_obj_t *sc, int i){
    int row = (i % 6) / 3; float X = (i / 6) * 420 + 8 + ((i % 6) % 3) * 137, Y = row * 134;
    const u2_dial *dl = &D->dial[i];
    const char *g = dl->is_album ? D->albums[dl->idx].g : D->songs[dl->idx].g;
    const char *nm = dl->is_album ? D->albums[dl->idx].name : D->songs[dl->idx].title;
    lv_obj_t *tc = R_(sc, X, Y, 132, 134, 0, 0, LV_OPA_TRANSP);            /* one container per tile: it is what gets built / dropped */
    g_dtile[i] = tc; lv_obj_add_event_cb(tc, dtile_del, LV_EVENT_DELETE, (void *)(intptr_t)i);
    R_(tc, 0, 3, 130, 130, 4, 0x000000, 115);                              /* the prototype's hard 0 3px shadow */
    ART_K(AK_ALBUM, tc, g, 0, 0, 130, 130, 4);
    lv_obj_t *scrim = R_(tc, 0, 130 - 52, 130, 52, 0, 0x000000, 0);
    if(dl->is_album){ lv_obj_t *bar = R_(tc, 0, 130 - 30, 130, 30, 0, 0x000000, 190); skin_box(bar, "albbar"); }      /* an album's name sits on a solid dark strip: it reads apart from the songs' soft fade */
    lv_obj_set_style_bg_color(scrim, C(0x000000), 0); lv_obj_set_style_bg_grad_color(scrim, C(0x000000), 0);
    lv_obj_set_style_bg_opa(scrim, 0, 0); lv_obj_set_style_bg_grad_dir(scrim, LV_GRAD_DIR_VER, 0);
    { static lv_grad_dsc_t gd; gd.dir = LV_GRAD_DIR_VER; gd.stops_count = 2; gd.stops[0] = (lv_gradient_stop_t){ .color = C(0x000000), .opa = 0, .frac = 0 }; gd.stops[1] = (lv_gradient_stop_t){ .color = C(0x000000), .opa = 184, .frac = 255 };
      lv_obj_set_style_bg_grad(scrim, &gd, 0); lv_obj_set_style_bg_opa(scrim, dl->is_album ? LV_OPA_TRANSP : LV_OPA_COVER, 0); }
    T_(tc, nm, 17, 600, 0xffffff, LV_OPA_COVER, 8, 104, 114, 20, LV_TEXT_ALIGN_LEFT);
    if(dl->is_album){ lv_obj_t *tg = R_(tc, 9, 8, 59.7f, 18, 2, 0x000000, 140); skin_box(tg, "albtag"); T_(tc, "ALBUM", 11, 700, 0xffffff, LV_OPA_COVER, 9, 8, 59.7f, 18, LV_TEXT_ALIGN_CENTER); }
    { lv_obj_t *fr = R_(tc, 0, 0, 130, 130, 0, 0, LV_OPA_TRANSP); lv_obj_remove_flag(fr, LV_OBJ_FLAG_CLICKABLE); if(!skin_box(fr, "dialframe")) lv_obj_delete(fr); }   /* a theme's frame over the whole tile */
    hit(tc, dl->is_album ? dial_album_tap : dial_song_tap, (void *)(intptr_t)dl->idx);   /* the whole tile is the target: its pop carries the fade, the name and the tags with the art */
    if(!dl->is_album) hold(tc, song_hold, (void *)(intptr_t)dl->idx);   /* hold a song tile: the same menu as the three dots */
}
static void dial_sync(void){
    lv_obj_t *sc = g_dsc; if(!sc || !D) return;
    float colpx = 142 * 0.72f; int sx = (int)lv_obj_get_scroll_x(sc);
    int c0 = (int)floorf(sx / colpx) - 2, c1 = c0 + (int)ceilf(360 / colpx) + 5;   /* viewport +/- 2 columns of margin */
    for(int i = 0; i < g_dn_; i++){
        int col = (i / 6) * 3 + (i % 6) % 3, want = col >= c0 && col <= c1;
        if(want && !g_dtile[i]) dial_tile(sc, i);
        else if(!want && g_dtile[i] && (col < c0 - 2 || col > c1 + 2)){ lv_obj_delete(g_dtile[i]); g_dtile[i] = NULL; }
    }
}
static void dsc_del(lv_event_t *e){ if(g_dsc == lv_event_get_target(e)) g_dsc = NULL; }
static int g_dp0; static int g_dpx;
static int g_dpin;   /* our own scroll_to_x raises scroll begin/end too: ignore those */
static void dial_pg_exec(void *o, int32_t v){ g_dpin = 1; lv_obj_scroll_to_x((lv_obj_t *)o, v, LV_ANIM_OFF); g_dpin = 0; }
static void dial_page_ev(lv_event_t *e){
    lv_obj_t *o = lv_event_get_target_obj(e); lv_event_code_t c = lv_event_get_code(e); int pw = S(420); if(g_dpin) return;
    if(c == LV_EVENT_SCROLL_BEGIN){ if(!g_dpin) u2_hint_mark(H_DIAL); lv_anim_delete(o, dial_pg_exec); g_dp0 = (int)lroundf(lv_obj_get_scroll_x(o) / (float)pw); g_dpx = (int)lv_obj_get_scroll_x(o); }
    else if(c == LV_EVENT_SCROLL_END && !lv_anim_get(o, dial_pg_exec)){
        int sx = (int)lv_obj_get_scroll_x(o), moved = sx - g_dpx, pg = g_dp0;
        if(moved > pw / 7) pg = g_dp0 + 1; else if(moved < -pw / 7) pg = g_dp0 - 1;
        if(pg < 0) pg = 0; { int last = (g_dn_ + 5) / 6 - 1; if(pg > last) pg = last; }
        lv_anim_t a; lv_anim_init(&a); lv_anim_set_var(&a, o); lv_anim_set_exec_cb(&a, dial_pg_exec); lv_anim_set_values(&a, sx, pg * pw);
        lv_anim_set_duration(&a, 260); lv_anim_set_path_cb(&a, lv_anim_path_ease_out); lv_anim_start(&a);
    }
}
/* Songs tab: [dial, snapped to 420-css pages, with page dots] above an A-Z list of every song, one scroller for both */
#define SL_H 70
#define SL_HH 400   /* the list starts 84 css below the scroller's top: the Speed Dial title and the dial above, then the "All songs" header */
#define SL_MAX 4096
#define DOTS_MAX 9   /* slots: with more pages the dots slide as a window and the ends shrink */
/* the song "..." sheet: the prototype's veil + pills; Add to queue goes to ui2's own Up Next list */
static lv_obj_t *g_sveil; static int g_ssong = -1;
/* a menu answers its tap, then leaves: the pressed button pops for a moment while the action already runs */
static void veil_out(lv_obj_t **vp){ lv_obj_t *v = *vp; if(!v) return; *vp = NULL; lv_obj_remove_flag(v, LV_OBJ_FLAG_CLICKABLE); lv_obj_delete_delayed(v, 170); }
static void sveil_del(lv_event_t *e){ if(g_sveil == lv_event_get_target(e)) g_sveil = NULL; }
static void song_menu_close_async(void *p){ (void)p; veil_out(&g_sveil); }
static void sheet_close(lv_event_t *e){ if(lv_event_get_target(e) != g_sveil || !g_sveil) return; lv_obj_t *v = g_sveil; g_sveil = NULL; lv_obj_delete_async(v); }
static int qv_ok(int s);
static void sheet_album(lv_event_t *e){ (void)e; int si = g_ssong; veil_out(&g_sveil); if(A && A->open_album && qv_ok(si)) A->open_album(D->songs[si].ai); }
static void sheet_artist(lv_event_t *e){
    (void)e; int si = g_ssong; veil_out(&g_sveil);
    if(!qv_ok(si) || !A || !A->open_artist) return;
    { int ai_ = art_for_credit(D->songs[si].artist); if(ai_ >= 0){ A->open_artist(ai_); return; } }
}
static int g_sgen;   /* the song menu was opened from the artist page: its fourth button goes to the song's genre */
static void sheet_genre(lv_event_t *e){
    (void)e; int si = g_ssong; veil_out(&g_sveil);
    if(!qv_ok(si) || !A || !A->open_genre) return;
    int ai = D->songs[si].ai; const char *gn = ai >= 0 && ai < D->n_albums ? D->albums[ai].genre : NULL;
    if(!gn || !gn[0]){ u2_toast_err(ERR_NO_GENRE, tr("No genre")); return; }
    for(int i = 0; i < D->n_genres; i++) if(D->genres[i] && !strcmp(D->genres[i], gn)){ A->open_genre(i); return; }
    u2_toast_err(ERR_NO_GENRE, tr("No genre"));
}
static void sheet_qnext(lv_event_t *e){ (void)e; int si = g_ssong; veil_out(&g_sveil); if(A && A->qnext && si >= 0){ A->qnext(si); u2_toast(D && D->now < 0 ? tr("Playing") : tr("Playing next")); } }
static void sheet_qadd(lv_event_t *e){ (void)e; int si = g_ssong; veil_out(&g_sveil); if(A && A->qadd && si >= 0){ A->qadd(si); u2_toast(D && D->now < 0 ? tr("Playing") : tr("Added to queue")); } }
static void mpill_exec(void *o, int32_t v){ lv_obj_set_style_opa(o, v, 0); lv_obj_set_style_translate_y(o, S(14) * (255 - v) / 255, 0); }
static void mpill_in(lv_obj_t *p, int i){
    lv_obj_set_style_opa(p, 0, 0); lv_obj_set_style_translate_y(p, S(14), 0);
    lv_anim_t a; lv_anim_init(&a); lv_anim_set_var(&a, p); lv_anim_set_exec_cb(&a, mpill_exec);
    lv_anim_set_values(&a, 0, 255); lv_anim_set_delay(&a, 45 * i); lv_anim_set_duration(&a, 200); lv_anim_set_path_cb(&a, lv_anim_path_ease_out); lv_anim_start(&a);
}
static void song_menu_open_in(lv_obj_t *par, int si){
    if(!par || !D || !qv_ok(si) || g_sveil) return;
    g_ssong = si; (void)song_menu_close_async;
    lv_obj_t *v = lv_obj_create(par); lv_obj_remove_style_all(v); g_sveil = v; lv_obj_add_event_cb(v, sveil_del, LV_EVENT_DELETE, NULL);
    lv_obj_set_size(v, 360, 360); lv_obj_set_pos(v, 0, 0);
    lv_obj_set_style_bg_color(v, C(u2r()->bg), 0); lv_obj_set_style_bg_opa(v, 232, 0);
    lv_obj_clear_flag(v, LV_OBJ_FLAG_SCROLLABLE); lv_obj_add_flag(v, LV_OBJ_FLAG_CLICKABLE); lv_obj_clear_flag(v, LV_OBJ_FLAG_GESTURE_BUBBLE);
    char up[64]; const char *t = D->songs[si].title; int k = 0; for(; t[k] && k < 63; k++) up[k] = (t[k] >= 'a' && t[k] <= 'z') ? t[k] - 32 : t[k]; up[k] = 0;
    T_(v, up, 19, 600, K_MUTE, LV_OPA_COVER, 60, 58, 380, 26, LV_TEXT_ALIGN_CENTER);
    static const char *L[4] = { "Play next", "Add to queue", "Go to album", "Go to artist" }; L[3] = g_sgen ? "Go to genre" : "Go to artist";
    for(int i = 0; i < 4; i++){
        lv_obj_t *p = R_(v, 100, 118 + i * 62, 300, 56, 16, K_PILL, LV_OPA_COVER);
        T_(p, tr(L[i]), 23, 600, K_LIGHT, LV_OPA_COVER, 0, 13, 300, 28, LV_TEXT_ALIGN_CENTER);
        hit(p, i == 3 ? (g_sgen ? sheet_genre : sheet_artist) : i == 2 ? sheet_album : i == 1 ? sheet_qadd : sheet_qnext, NULL); mpill_in(p, i);
    }
    lv_obj_t *x = R_(v, 210, 420, 80, 36, 0, 0, LV_OPA_TRANSP); T_(v, tr("CANCEL"), 15, 600, K_MUTE, LV_OPA_COVER, 210, 420, 80, 36, LV_TEXT_ALIGN_CENTER);
    hit(v, sheet_close, NULL); (void)x;
}
static void song_menu_open(int si){ song_menu_open_in(g_hroot, si); }
static lv_obj_t *g_arroot;
static void song_hold(lv_event_t *e){ lv_obj_t *t = lv_event_get_current_target(e); g_sgen = 0; for(lv_obj_t *q = t; q; q = lv_obj_get_parent(q)) if(q == g_arroot){ g_sgen = 1; break; } song_menu_open_in(lv_obj_get_screen(t), (int)(intptr_t)lv_event_get_user_data(e)); }
static int g_sord[SL_MAX], g_sn; static lv_obj_t *g_srow[SL_MAX], *g_sart[SL_MAX];   /* g_sart: a row's real cover, made only once the row is on screen and the list is slow */ static lv_obj_t *g_ssc; static sb_t g_ssb; static fade_t g_sfd; static float g_sview = .5f;
static int g_sdy = 302; static lv_obj_t *g_sdot[DOTS_MAX]; static lv_obj_t *g_sbar; static int g_snp, g_spage = -1;
/* level of detail for the songs list: a row is a bare skeleton (one grey card with three bars, a handful of cheap shapes) while the list is flying or the real row is still queued,
 * then the real row replaces it in place. Only rows near the window exist at all; nothing walks the whole list on a scroll. */
static lv_obj_t *g_ssk[SL_MAX]; static int g_sblo = 1 << 30, g_sbhi = -1;
static void ssk_kill(int k){ if(g_ssk[k]){ lv_obj_delete(g_ssk[k]); g_ssk[k] = NULL; } }
static float g_spv;   /* how fast the songs list is moving, px/s */
static void ssk_make(int k){
    if(g_ssk[k] || g_srow[k]) return;
    lv_obj_t *c = R_(g_ssc, 64, SL_HH + k * SL_H, 372, 64, 3, 0, LV_OPA_TRANSP); g_ssk[k] = c; lv_obj_remove_flag(c, LV_OBJ_FLAG_CLICKABLE);
    g_nobind = 1; R_(c, 12, 5, 54, 54, 8, 0xffffff, 18);
    if(k < g_sn) T_(c, D->songs[g_sord[k]].title, 25, 700, 0xffffff, 70, 80, 6.5f, 238, 29, LV_TEXT_ALIGN_LEFT);   /* a medium scroll: the title is already there, only the cover and the details wait */
    else R_(c, 80, 14, 170 + (k * 37) % 70, 14, 7, 0xffffff, 22);
    g_nobind = 0;   /* plain flat shapes: no colour, no effects */
}
static int song_cmp(const void *a, const void *b){ return strcasecmp(D->songs[*(const int *)a].title, D->songs[*(const int *)b].title); }
static void srow_del(lv_event_t *e){ int k = (int)(intptr_t)lv_event_get_user_data(e); if(k >= 0 && k < SL_MAX && g_srow[k] == lv_event_get_target(e)){ g_srow[k] = NULL; g_sart[k] = NULL; } }
/* the Songs ring (state): while the rim is held the track opens to 180 deg and the finger's ANGLE around the middle of the screen moves through the list */
static void rg_fade(void *o, int32_t v);
static void thr_exec(void *o, int32_t v);
static int g_pre_lo = 1 << 30, g_pre_hi = -1;   /* rows built ahead of a flick, at the spot where it will land */
static void rg_geo(void *o, int32_t v);
static void ssc_del(lv_event_t *e){ if(g_ssc == lv_event_get_target(e)){ lv_anim_delete(NULL, thr_exec); lv_anim_delete(&g_rg, rg_fade); lv_anim_delete(&g_rg, rg_geo); g_pre_hi = -1; g_pre_lo = 1 << 30; for(int i = 0; i < 8; i++){ if(g_isls[i].p && lv_obj_is_valid(g_isls[i].p)){ lv_obj_set_style_opa(g_isls[i].p, 255, 0); lv_obj_set_style_translate_y(g_isls[i].p, 0, 0); } if(g_minis[i].p && lv_obj_is_valid(g_minis[i].p)){ lv_obj_set_style_opa(g_minis[i].p, 255, 0); lv_obj_set_style_translate_y(g_minis[i].p, 0, 0); } } for(int i = 0; i < g_isl_nk; i++){ lv_obj_t *c = g_isl_kid[i]; if(c && lv_obj_is_valid(c)){ lv_obj_set_style_opa(c, 255, 0); lv_obj_set_style_translate_y(c, 0, 0); } } memset(&g_rg, 0, sizeof g_rg); g_ssc = NULL; memset(g_ssk, 0, sizeof g_ssk); g_sblo = 1 << 30; g_sbhi = -1; memset(g_sdot, 0, sizeof g_sdot); g_sbar = NULL; } }
static uint32_t art_rgb(const char *g){   /* the colour a cover stands in as: its main colour, or a gradient's average */
    const char *sep = g ? strchr(g, 1) : NULL; u2_pal p;
    if(g && !sep) return avg_col(g);
    uint32_t m; if(sep && u2dev_thumb(sep + 1, &m, 0)) return m;   /* a peek: the thumbnail's stored main colour, never a cover read */
    (void)p; return 0x2a2d3d;
}
static void song_more(lv_event_t *e){ int i = (int)(intptr_t)lv_event_get_user_data(e); g_sgen = 0; song_menu_open(i); }
static void srow_make(int k){
    ssk_kill(k);
    lv_obj_t *sc = g_ssc; int si = g_sord[k]; const u2_song *sg = &D->songs[si]; float y = SL_HH + k * SL_H;
    lv_obj_t *row = R_(sc, 64, y, 372, 64, 3, D->now == si ? u2r()->surf : 0, D->now == si ? LV_OPA_COVER : LV_OPA_TRANSP);
    g_srow[k] = row; lv_obj_add_event_cb(row, srow_del, LV_EVENT_DELETE, (void *)(intptr_t)k);
    R_(row, 12, 5, 54, 54, 8, art_rgb(sg->g), LV_OPA_COVER);   /* one flat colour (the cover's main) until the real art is wanted: rows that fly past never pay for a cover */
    g_sart[k] = NULL;
    if(D->now != si) R_(row, 80, 63, 292, 1, 0, 0xffffff, 20);   /* a hairline between rows (the playing row is the pill instead) */
    T_(row, sg->title, 25, 700, 0xffffff, LV_OPA_COVER, 80, 6.5f, 238, 29, LV_TEXT_ALIGN_LEFT);
    char sub[96]; sub_fit(sub, sizeof sub, sg->artist, sg->dur_s, 19, 500, 238);
    T_(row, sub, 19, 500, K_MUTE, LV_OPA_COVER, 80, 35.5f, 238, 22, LV_TEXT_ALIGN_LEFT);
    hit(row, song_tap, (void *)(intptr_t)si); swipe_attach(row, SW_SONG, si);
    lv_obj_t *mo = R_(row, 306, 0, 68, 64, 0, 0, LV_OPA_TRANSP); IC_(mo, "dots", 19, 33, 22, K_CHIP); hit(mo, song_more, (void *)(intptr_t)si); lv_obj_set_ext_click_area(mo, S(6));
}
static void ssc_sync(void);
static void ssc_again(lv_timer_t *t){ (void)t; ssc_sync(); }
static void ssc_sync(void){
    lv_obj_t *sc = g_ssc; if(!sc || !D) return;
    float sy = lv_obj_get_scroll_y(sc) / 0.72f;
    int k0 = (int)floorf((sy - SL_HH) / SL_H) - 2, k1 = k0 + (int)ceilf(374.f / SL_H) + 5;
    uint32_t t0 = lv_tick_get(); int made = 0, left = 0;
    /* skeletons only while the list is flying (more than about two screens a second); real rows and covers the moment it slows */
    static uint32_t sp_t; static int sp_sy; static float sp_v; uint32_t sp_now = lv_tick_get(); int cur_sy = (int)lv_obj_get_scroll_y(sc);
    if(!sp_t || sp_now - sp_t >= 24){ sp_v = sp_t ? fabsf((float)(cur_sy - sp_sy)) / (float)(sp_now - sp_t) * 1000.f : 0.f; sp_t = sp_now; sp_sy = cur_sy; }
    g_spv = sp_v; int fast = sp_v > 700.f;
    int lo = g_sblo < k0 - 4 ? g_sblo : k0 - 4, hi = g_sbhi > k1 + 4 ? g_sbhi : k1 + 4; if(lo < 0) lo = 0; if(hi >= g_sn) hi = g_sn - 1;
    int nlo = 1 << 30, nhi = -1;
    for(int k = lo; k <= hi; k++){
        int want = k >= k0 && k <= k1;
        if(want && !g_srow[k]){
            if(!fast && (made < 1 || lv_tick_get() - t0 < 10)){ srow_make(k); made++; }   /* as many real rows as fit in ~10 ms */
            else { ssk_make(k); left++; }                  /* a skeleton now, the real row on a later pass */
        } else if(!want && (k < k0 - 3 || k > k1 + 3) && !(k >= g_pre_lo && k <= g_pre_hi)){
            if(g_srow[k]){ lv_obj_delete(g_srow[k]); g_srow[k] = NULL; }
            ssk_kill(k);
        }
        if(g_srow[k] || g_ssk[k]){ if(k < nlo) nlo = k; if(k > nhi) nhi = k; }
    }
    g_sblo = nlo; g_sbhi = nhi;
    if(left){ lv_timer_t *tm = lv_timer_create(ssc_again, 16, NULL); lv_timer_set_repeat_count(tm, 1); }
    int total = (int)lv_obj_get_scroll_bottom(sc) + (int)lv_obj_get_scroll_y(sc); if(total < 1) total = 1;
    if(g_ssb.thm && !g_rg.on){ sb_set(&g_ssb, (float)lv_obj_get_scroll_y(sc) / total, g_sview);
      int kt = (int)floorf((sy - SL_HH) / SL_H + .5f); if(kt < 0) kt = 0; if(kt >= g_sn) kt = g_sn - 1;
      if(g_sn){ char l[2]; letter_of(D->songs[g_sord[kt]].title, l); bub_show(&g_ssb, (float)lv_obj_get_scroll_y(sc) / total, l); } }
    {   /* the real covers: only for rows on screen, at most 2 a pass, and none while the list is flying (the flat colours show; the art arrives as it slows) */
        static int last_sy; int dy = abs((int)lv_obj_get_scroll_y(sc) - last_sy); last_sy = (int)lv_obj_get_scroll_y(sc);
        int v0 = (int)floorf((sy - SL_HH) / SL_H), v1 = v0 + (int)ceilf(500.f / SL_H), need = 0, loaded = 0;
        for(int k = v0 > 0 ? v0 : 0; k <= v1 && k < g_sn; k++) if(g_srow[k] && !g_sart[k]){
            if(dy <= (g_sn <= 300 ? 9 : g_sn >= 2000 ? 2 : 9 - (g_sn - 300) * 7 / 1700) && loaded < 2 && !fast){   /* and before covers are fetched */ g_sart[k] = ART_K(AK_SONG, g_srow[k], D->songs[g_sord[k]].g, 12, 5, 54, 54, 8); lv_obj_move_to_index(g_sart[k], 1); loaded++; }
            else need = 1; }
        if(need){ lv_timer_t *tm = lv_timer_create(ssc_again, 50, NULL); lv_timer_set_repeat_count(tm, 1); }
    }
    for(int k = k0 > 0 ? k0 : 0; k <= k1 && k < g_sn; k++) if(g_srow[k]){ lv_obj_t *im = lv_obj_get_child(g_srow[k], 0);
        int cy = (int)lrintf(lv_obj_get_y(sc) + S(SL_HH + k * SL_H + 32) - lv_obj_get_scroll_y(sc));
        if(im) grow_img(im, cy); if(g_sart[k]) grow_img(g_sart[k], cy); }
    fade_set(&g_sfd, lv_obj_get_scroll_y(sc) / 0.72f, total / 0.72f);
    { uint32_t el = lv_tick_get() - t0; if(el > 20) fprintf(stderr, "u2perf songs sync %ums made=%d left=%d\n", (unsigned)el, made, left); }
}
static void dial_dots(void){
    if(!g_dsc || g_snp < 2) return;
    int pg = (int)lrintf(lv_obj_get_scroll_x(g_dsc) / (420 * 0.72f)); if(pg < 0) pg = 0; if(pg >= g_snp) pg = g_snp - 1;
    if(pg == g_spage) return; int first = g_spage < 0; g_spage = pg;
    int nd = g_snp < DOTS_MAX ? g_snp : DOTS_MAX, ws = 0;
    if(g_snp > DOTS_MAX){ ws = pg - DOTS_MAX / 2; if(ws < 0) ws = 0; if(ws > g_snp - DOTS_MAX) ws = g_snp - DOTS_MAX; }
    float w = nd * 6 + (nd - 1) * 7, x0 = 250 - w / 2;
    for(int i = 0; i < nd; i++){ lv_obj_t *d = g_sdot[i]; if(!d) continue;
        int page = ws + i, edge = g_snp > DOTS_MAX && ((i == 0 && ws > 0) || (i == nd - 1 && ws < g_snp - DOTS_MAX)), sz = S(edge ? 4 : 6);
        lv_obj_set_size(d, sz, sz); lv_obj_set_pos(d, S(x0 + i * 13) + (S(6) - sz) / 2, S(g_sdy) + (S(6) - sz) / 2);
        skin_dot_dial(d, page == pg, K_LIGHT, u2r()->line);
        if(page == pg && !first) pulse(d, 150); }   /* the dot you land on swells for a moment */
}
static void dial_scroll_cb(lv_event_t *e){ (void)e; dial_sync(); dial_dots(); }
/* a swipe throws the list like the Albums carousel: a slow drag moves row by row, a quick flick sends it screens away (the stock momentum is off; this is the throw) */
#define THN 16
static struct { uint32_t t[THN]; int y[THN]; int n; } g_thr; static int g_in_thr, g_thr_dir, g_thr_ly, g_thr_same; static float g_thr_av; static lv_timer_t *g_thr_hold;   /* g_in_thr: the throw's own scroll steps are not the finger */
static void pre_tick(lv_timer_t *tm){   /* build the rows (and their covers) where the flick will land, a little at a time while it flies */
    if(!g_ssc || g_pre_hi < 0){ lv_timer_delete(tm); return; }
    uint32_t t0 = lv_tick_get(); int todo = 0;
    for(int k = g_pre_lo; k <= g_pre_hi && k < g_sn; k++){ if(k < 0) continue; if(!g_srow[k]){ if(lv_tick_get() - t0 < 8) srow_make(k); else todo = 1; } }
    if(!todo){ int loaded = 0; for(int k = g_pre_lo + 2; k <= g_pre_hi - 2 && k < g_sn && loaded < 1; k++) if(g_srow[k] && !g_sart[k]){ g_sart[k] = ART_K(AK_SONG, g_srow[k], D->songs[g_sord[k]].g, 12, 5, 54, 54, 8); lv_obj_move_to_index(g_sart[k], 1); loaded++; }
        if(!loaded){ lv_timer_delete(tm); return; } }
}
static void ssc_pre(int to){
    float sy = to / 0.72f; int k0 = (int)floorf((sy - SL_HH) / SL_H) - 2, k1 = k0 + (int)ceilf(374.f / SL_H) + 5; if(k0 < 0) k0 = 0; if(k1 >= g_sn) k1 = g_sn - 1;
    g_pre_lo = k0; g_pre_hi = k1; lv_timer_create(pre_tick, 30, NULL);
}
static void thr_done(lv_anim_t *a){ (void)a; g_pre_hi = -1; g_pre_lo = 1 << 30; }
static int32_t thr_path(const lv_anim_t *a){ float x = a->duration ? (float)a->act_time / (float)a->duration : 1.f; if(x > 1.f) x = 1.f; float q = 1.f - x, q2 = q * q; float y = 1.f - q2 * q2 * q;   /* quintic: a long, soft tail that eases into place */ return a->start_value + (int32_t)lrintf((a->end_value - a->start_value) * y); }
static void thr_exec(void *o, int32_t v){ (void)o; if(g_ssc){ g_thr_ly = v; g_in_thr = 1; lv_obj_scroll_to_y(g_ssc, v, LV_ANIM_OFF); g_in_thr = 0; } }
static void thr_hold_tick(lv_timer_t *t){   /* a finger that STAYS on a flying list stops it; a brush or a bounce of the touch panel does not */
    g_thr_hold = NULL; lv_timer_delete(t); lv_indev_t *in = lv_indev_get_next(NULL);
    if(in && lv_indev_get_state(in) == LV_INDEV_STATE_PRESSED && g_ssc && !g_thr_same){ lv_anim_delete(NULL, thr_exec); g_pre_hi = -1; g_pre_lo = 1 << 30; g_thr.n = 0; }
}
static uint32_t g_ssc_move;   /* the last tick the Songs list moved (the swipe hint waits for it to be still) */
static void ssc_scroll_cb(lv_event_t *e){
    (void)e; g_ssc_move = lv_tick_get(); if(g_ssc && !g_rg.on && !g_in_thr){
        if(lv_anim_get(&g_thr, thr_exec)){
            int fy = (int)lv_obj_get_scroll_y(g_ssc);
            if(g_thr_av > 1500.f){   /* a fast throw: only a swipe AGAINST it stops it; a swipe the same way, or a touch, lets it carry on */
                int dy = fy - g_thr_ly;
                if(dy * g_thr_dir < -(int)S(8)){ lv_anim_delete(NULL, thr_exec); g_thr.n = 0; g_thr_same = 0; }
                else { if(dy * g_thr_dir > (int)S(8)) g_thr_same = 1; ssc_sync(); return; } }
            else { lv_anim_delete(NULL, thr_exec); g_thr.n = 0; } }   /* a slow glide: the finger takes over the list */
        int y = (int)lv_obj_get_scroll_y(g_ssc); uint32_t now = lv_tick_get();
        if(g_thr.n == 0 || y != g_thr.y[g_thr.n - 1]){ int i; if(g_thr.n >= THN){ i = THN - 1; for(int k = 0; k < THN - 1; k++){ g_thr.t[k] = g_thr.t[k + 1]; g_thr.y[k] = g_thr.y[k + 1]; } } else i = g_thr.n++; g_thr.t[i] = now; g_thr.y[i] = y; }
        if(g_rg.cnt){ static int ly; static uint32_t lt; if(now > lt){ float inst = fabsf((float)(y - ly)) * 1000.f / (float)(now - lt); g_rg.sp = g_rg.sp * .5f + inst * .5f; g_rg.spt = now; } ly = y; lt = now; } }
    if(g_in_thr && g_rg.cnt){ static int ly2; static uint32_t lt2; uint32_t nw = lv_tick_get(); int y2 = (int)lv_obj_get_scroll_y(g_ssc); if(nw > lt2){ float inst = fabsf((float)(y2 - ly2)) * 1000.f / (float)(nw - lt2); g_rg.sp = g_rg.sp * .5f + inst * .5f; g_rg.spt = nw; } ly2 = y2; lt2 = nw; }
    ssc_sync();
}
static void ssc_press_cb(lv_event_t *e){ (void)e;
    if(lv_anim_get(&g_thr, thr_exec)){ g_thr_same = 0; if(g_thr_hold) lv_timer_delete(g_thr_hold); g_thr_hold = lv_timer_create(thr_hold_tick, g_thr_av > 1500.f ? 240 : 130, NULL); return; }   /* a flying list: stop only if the finger stays */
    g_thr.n = 0; g_pre_hi = -1; g_pre_lo = 1 << 30; }
/* the speed of the finger at lift, in px/s over the last `win` ms (0 if there are not two samples inside it) */
static float thr_vel(int win){ int j = g_thr.n - 1, i0 = j; while(i0 > 0 && g_thr.t[j] - g_thr.t[i0 - 1] <= (uint32_t)win) i0--; float dt = (float)(g_thr.t[j] - g_thr.t[i0]); if(dt < 8.f) return 0.f; return (g_thr.y[j] - g_thr.y[i0]) / dt * 1000.f; }
static void ssc_end_cb(lv_event_t *e){
    (void)e; lv_obj_t *sc = g_ssc; if(!sc || g_rg.on || g_thr.n < 2){ g_thr.n = 0; return; }   /* the arc is an absolute position: no throw */ uint32_t now = lv_tick_get();
    int j = g_thr.n - 1; uint32_t gap = now - g_thr.t[j]; if(gap > 260){ g_thr.n = 0; return; }   /* really stopped before the finger lifted (a slow frame is not a stop: up to 260 ms is forgiven) */
    float vA = thr_vel(110), vB = thr_vel(300), v = vA;   /* forgiveness at the lift: a hand that curls back or eases off in the last moments still throws the way it was going */
    if(vB != 0.f && ((vA > 0) != (vB > 0) || vA == 0.f) && fabsf(vA) < .6f * fabsf(vB)) v = vB * .85f;
    else if(fabsf(vA) < fabsf(vB)) v = .5f * (vA + vB);
    if(gap > 90) v *= 1.f - (gap - 90) / 340.f;
    g_thr.n = 0;      /* px / s, + = down the list */
    if(fabsf(v) < 250.f) return;
    float av = fabsf(v) > 7000.f ? 7000.f : fabsf(v), dist = av * (0.45f + av / 7000.f * 1.1f); if(v < 0) dist = -dist;   /* a quick flick travels far, a gentle one only a little */
    int cur = (int)lv_obj_get_scroll_y(sc), mx = cur + (int)lv_obj_get_scroll_bottom(sc), to = cur + (int)dist; if(to < 0) to = 0; if(to > mx) to = mx; if(to == cur) return;
    lv_anim_t a; lv_anim_init(&a); lv_anim_set_var(&a, &g_thr); lv_anim_set_exec_cb(&a, thr_exec); lv_anim_set_values(&a, cur, to); g_thr_dir = to > cur ? 1 : -1; g_thr_av = av; g_thr_same = 0;
    int ms = (int)(5.f * fabsf(dist) / av * 1000.f); if(ms < 1100) ms = 1100; if(ms > 4400) ms = 4400; lv_anim_set_duration(&a, ms); lv_anim_set_path_cb(&a, thr_path); lv_anim_set_completed_cb(&a, thr_done); ssc_pre(to);   /* friction: starts at the finger's own speed and bleeds off slowly */ lv_anim_start(&a);
}

/* ---- the Songs ring: hold the rim bar and the track opens up to 180 deg, top to bottom. The finger's ANGLE is an absolute spot on the track, and the
 * track shows a WINDOW of the list: slow finger = a small window with a tick per song (zoomed in, fine control); fast finger = the window grows to the whole
 * list with a marker per letter (zoomed out, long jumps). The window re-centres so the list never jumps when the zoom changes. ---- */
static float rg_ang_raw(lv_point_t p){ return atan2f(p.y / 0.72f - 250.f, p.x / 0.72f - 250.f) * 180.f / 3.14159265f; }   /* from 3 o'clock, clockwise (down is +) */
static const char *rg_song_title(int k){ return D->songs[g_sord[k]].title; }
static float rg_fk(int k){ float f = (g_rg.hh + k * g_rg.rh + g_rg.rh / 2.f - g_rg.vh) * 0.72f / (float)g_rg.mx; return f < 0 ? 0 : f > 1 ? 1 : f; }   /* the scroll fraction that puts row k in the middle of the view */
static int rg_kof(float frac){ int k = (int)floorf((frac * g_rg.mx / 0.72f + g_rg.vh - g_rg.hh - g_rg.rh / 2.f) / g_rg.rh + .5f); return k < 0 ? 0 : k >= g_rg.n ? g_rg.n - 1 : k; }   /* and back: the row in the middle of the view */
static void rg_pt(float deg, float r, float *x, float *y){ float a = deg * 3.14159265f / 180.f; *x = 250.f + r * cosf(a); *y = 250.f + r * sinf(a); }
static float rg_half(void){ float e = g_rg.te; if(e < -.12f) e = -.12f; return 28.f + (g_rg.H - 28.f) * e; }   /* H: half the open angle, grows with the list (250 deg at 2000 songs) */
static void rg_trk_ang(int a0, int a1){ lv_arc_set_bg_angles(g_rg.sb->trk, a0, a1); if(g_rg.shd) lv_arc_set_bg_angles(g_rg.shd, a0, a1); }   /* the track and its dark outline move together */
static void rg_place(float sc){   /* lay the ticks and end bars out at their stored spots, squashed to sc about their own middle (1 = full size) */
    int cx = S(250);
    for(int i = 0; i < g_rg.tn; i++){ lv_obj_t *t = g_rg.tk[i]; int len = (int)lrintf(g_rg.tlen[i] * sc), h = (int)lrintf(g_rg.thh * sc); if(len < 1) len = 1; if(h < 1) h = 1;
        int rin = g_rg.trin[i] + (g_rg.tlen[i] - len) / 2;
        lv_obj_set_size(t, len, h); lv_obj_set_pos(t, cx + rin, cx - h / 2); lv_obj_set_style_transform_pivot_x(t, -rin, 0); lv_obj_set_style_transform_pivot_y(t, h / 2, 0); lv_obj_set_style_transform_rotation(t, (int)lrintf(g_rg.tang[i] * 10.f), 0); }
    for(int i = 0; i < 2; i++){ lv_obj_t *e = g_rg.en[i]; if(!e || !g_rg.ecx[i]) continue; int w = (int)lrintf(S(27) * sc), h = (int)lrintf(S(9) * sc); if(w < 1) w = 1; if(h < 1) h = 1;
        lv_obj_set_size(e, w, h); lv_obj_set_style_transform_pivot_x(e, w / 2, 0); lv_obj_set_style_transform_pivot_y(e, h / 2, 0); lv_obj_set_style_transform_rotation(e, (int)lrintf(g_rg.eang[i] * 10.f), 0); lv_obj_set_pos(e, g_rg.ecx[i] - w / 2, g_rg.ecy[i] - h / 2); }
}
static void rg_mkplace(void){   /* a pin where the list was when you touched down: it starts on the thumb and rides out along the arc as it opens. Its foot is on the arc's inner edge, the stem points inward, the round head is at the end. As the arc closes the head sinks to the arc's edge and the stem shrinks away */
    if(!g_rg.mk || !g_rg.mkd) return; float e = g_rg.te, k = g_rg.on ? 1.f : g_rg.t, aopen = -g_rg.H + 2 * g_rg.H * g_rg.mku, a = g_rg.mkae + (aopen - g_rg.mkae) * e, x, y;
    k = g_rg.on ? 1.f : g_rg.pnk; int cx = S(250), rout = S(230), rin = rout - (int)lrintf((S(230) - S(206)) * k), len = rout - rin, h = S(3), d = S(22); if(len < 1) len = 1;
    lv_obj_set_size(g_rg.mk, len, h); lv_obj_set_pos(g_rg.mk, cx + rin, cx - h / 2); lv_obj_set_style_transform_pivot_x(g_rg.mk, -rin, 0); lv_obj_set_style_transform_pivot_y(g_rg.mk, h / 2, 0); lv_obj_set_style_transform_rotation(g_rg.mk, (int)lrintf(a * 10.f), 0);
    rg_pt(a, 230.f - 32.f * k, &x, &y); lv_obj_set_pos(g_rg.mkd, S(x) - d / 2, S(y) - d / 2);
}
static void mk_drop_exec(void *o, int32_t v){ (void)o; float x = v / 1000.f; g_rg.pnk = 1.f - x * x; rg_mkplace(); }   /* released: the head runs on outward along its own angle into the arc, the stem shortening to fit */
static void mk_drop_start(void){ lv_anim_delete(&g_rg, mk_drop_exec); lv_anim_t a; lv_anim_init(&a); lv_anim_set_var(&a, &g_rg); lv_anim_set_exec_cb(&a, mk_drop_exec); lv_anim_set_values(&a, 0, 1000); lv_anim_set_duration(&a, 650); lv_anim_set_path_cb(&a, lv_anim_path_linear); lv_anim_start(&a); }
static void mk_pop_exec(void *o, int32_t v){ (void)o; if(!g_rg.mkd) return; float p = v / 1000.f; int sc = (int)lrintf(256.f + 230.f * (1.f - p) * (1.f - p) + 150.f * sinf(3.14159f * p) * (1.f - p)); lv_obj_set_style_transform_scale(g_rg.mkd, sc, 0); }
static void mk_pop_start(void){   /* the pin head arrives big, swells a touch more, then settles to its size, to catch the eye */
    if(!g_rg.mkd || !g_rg.big || u2_saver()) return; lv_anim_delete(&g_rg, mk_pop_exec);   /* battery saver: no flourish */ lv_anim_t a; lv_anim_init(&a); lv_anim_set_var(&a, &g_rg); lv_anim_set_exec_cb(&a, mk_pop_exec); lv_anim_set_values(&a, 0, 1000); lv_anim_set_duration(&a, 900); lv_anim_set_path_cb(&a, lv_anim_path_ease_out); lv_anim_start(&a);
}
static void rg_follow(void){   /* ticks and end bars ride the arc as it opens and closes: fixed fractions along it, so they slide back with it as it shrinks */
    float half = rg_half();
    for(int i = 0; i < g_rg.tn; i++) g_rg.tang[i] = -half + 2 * half * g_rg.tu[i];
    for(int i = 0; i < 2; i++){ float ex, ey, ea = (i ? half : -half) + (i ? 1.5f : -1.5f); rg_pt(ea, 229.5f, &ex, &ey); g_rg.eang[i] = ea; g_rg.ecx[i] = S(ex); g_rg.ecy[i] = S(ey); }
    rg_place(1.f); rg_mkplace();
}
static lv_timer_t *g_cnt_tm;
static void cnt_tick(lv_timer_t *tm){   /* "1340/2500": always while the thumb is held; while the list itself glides it fades out as the speed drops */
    if(!g_rg.sc || !g_rg.cnt || !lv_obj_is_valid(g_rg.cnt)){ g_cnt_tm = NULL; lv_timer_delete(tm); return; }
    uint32_t now = lv_tick_get(); float sp = g_rg.sp * expf(-(float)(now - g_rg.spt) / 140.f), o = g_rg.on ? 1.f : sp / 1100.f; if(o > 1.f) o = 1.f; if(o < .02f) o = 0.f;
    if(o > 0.f){ int mx = g_rg.mx > 2 ? g_rg.mx : 1; float fr = g_rg.on ? g_rg.frac : lv_obj_get_scroll_y(g_rg.sc) / (float)mx; int kk = rg_kof(fr); if(kk < 0) kk = 0; if(kk >= g_rg.n) kk = g_rg.n - 1;
        char tb[32]; snprintf(tb, sizeof tb, "%d/%d", kk + 1, g_rg.n); if(strcmp(lv_label_get_text(g_rg.cnt), tb)) lv_label_set_text(g_rg.cnt, tb);
        lv_obj_update_layout(g_rg.cnt); lv_obj_set_pos(g_rg.cnt, S(250) - lv_obj_get_width(g_rg.cnt) / 2, S(mini_up() ? 350 : 436)); }   /* above the Now Playing island when it is up */
    lv_obj_set_style_opa(g_rg.cnt, (int)(255.f * o), 0);
}
static void rg_pill_tick(lv_timer_t *tm){   /* the letter bubble is a small spring: it trails the finger, leads a little when the finger moves left, and wobbles */
    if(!g_rg.sc || !g_rg.pill || (!g_rg.on && g_rg.t < .01f)){ g_rg.ptm = NULL; lv_timer_delete(tm); return; }
    uint32_t now = lv_tick_get();
    if(g_rg.mk && g_rg.mkd){ uint32_t age = now - g_rg.mkt0; int o = !g_rg.big ? 0 : age < 10000 ? 255 : age < 15000 ? (int)(255.f * (1.f - (age - 10000) / 5000.f)) : 0; if(g_rg.mkc) lv_obj_set_style_opa_layered(g_rg.mkc, o, 0); }   /* the pin stays solid for 4 s, then fades away over 5 s */
    float dt = (now - g_rg.pt) / 1000.f; g_rg.pt = now; if(dt < .004f) dt = .004f; if(dt > .05f) dt = .05f;
    float rawvx = (g_rg.fx - g_rg.ffx) / dt, rawvy = (g_rg.fy - g_rg.ffy) / dt; g_rg.ffx = g_rg.fx; g_rg.ffy = g_rg.fy;
    float kk = 1.f - powf(.6f, dt / .016f); g_rg.fvx += (rawvx - g_rg.fvx) * kk; g_rg.fvy += (rawvy - g_rg.fvy) * kk;
    float lead = g_rg.fvx * .06f; if(lead < -46.f) lead = -46.f; if(lead > 20.f) lead = 20.f;   /* the finger going left pulls it further left */
    float tx = g_rg.fx - 160.f + lead, ty = g_rg.fy - 37.f + g_rg.fvy * .03f; if(ty < 14.f) ty = 14.f; if(ty > 420.f) ty = 420.f;
    int n = (int)ceilf(dt / .008f); float h = dt / n;
    for(int i = 0; i < n; i++){ float cyc = g_rg.pys + 37.f - 250.f, ed = 250.f - sqrtf(fmaxf(0.f, 250.f * 250.f - cyc * cyc)) + 5.f, wall = g_rg.pxs < ed ? (ed - g_rg.pxs) * 700.f : 0.f;   /* the round screen's edge pushes the bubble back */
        g_rg.pvx += (200.f * (tx - g_rg.pxs) + wall - 13.f * g_rg.pvx) * h; g_rg.pvy += (200.f * (ty - g_rg.pys) - 13.f * g_rg.pvy) * h; g_rg.pxs += g_rg.pvx * h; g_rg.pys += g_rg.pvy * h; }
    lv_obj_set_pos(g_rg.pill, S(g_rg.pxs), S(g_rg.pys));
    if(g_rg.ln2){ g_rg.lp2[0] = (lv_point_precise_t){ S(g_rg.pxs + 42.f), S(g_rg.pys + 37.f) }; g_rg.lp2[1] = (lv_point_precise_t){ S(g_rg.thx), S(g_rg.thy) }; lv_line_set_points(g_rg.ln2, g_rg.lp2, 2); }   /* the bubble is tied to the thumb too, more faintly */
}
static int32_t rg_spring2(const lv_anim_t *a){   /* closing: crisper and a bit more exaggerated */
    float x = a->duration ? (float)a->act_time / (float)a->duration : 1.f; if(x >= 1.f) return a->end_value;
    float y = 1.f - expf(-5.2f * x) * cosf(10.2f * x); return a->start_value + (int32_t)lrintf((a->end_value - a->start_value) * y);
}
static int32_t rg_spring(const lv_anim_t *a){   /* a soft damped wobble: past the mark, back under it a touch, then still */
    float x = a->duration ? (float)a->act_time / (float)a->duration : 1.f; if(x >= 1.f) return a->end_value;
    float y = 1.f - expf(-7.f * x) * cosf(7.54f * x); return a->start_value + (int32_t)lrintf((a->end_value - a->start_value) * y);
}
static void rg_opa(void){
    if(g_rg.tkc) lv_obj_set_style_opa_layered(g_rg.tkc, (int)(g_rg.tko * g_rg.t), 0);   /* every tick and the letter ring fade as one layer */
    for(int i = 0; i < 27; i++) if(g_rg.lab[i]) lv_obj_set_style_opa(g_rg.lab[i], (int)(g_rg.lbo[i] * g_rg.t), 0);
    for(int i = 0; i < 2; i++) if(g_rg.en[i]) lv_obj_set_style_opa(g_rg.en[i], g_rg.big ? (int)(255 * g_rg.t) : 0, 0);
}
static void rg_vis(void){   /* thumb, pill, ticks, letter markers for the current window */
    if(!g_rg.sb->thm || !g_rg.sb->trk || !g_rg.dot) return;
    float half = rg_half(), ac = -half + 2 * half * g_rg.u; g_rg.ac = ac;
    { float a1 = ac - 6, a2 = ac + 6; int s1 = (int)lrintf(a1 < 0 ? 360 + a1 : a1) % 360, s2 = (int)lrintf(a2 < 0 ? 360 + a2 : a2) % 360;
      lv_arc_set_bg_angles(g_rg.sb->thm, s1, s2);
      rg_trk_ang((int)lrintf(-half < 0 ? 360 - half : -half) % 360, (int)lrintf(half) % 360); }
    float lo = g_rg.c - g_rg.w / 2, mx = (float)g_rg.mx;
    float kmin = (lo * mx - g_rg.hh) / g_rg.rh, kmax = ((lo + g_rg.w) * mx - g_rg.hh) / g_rg.rh, cnt = kmax - kmin;
    float lvz = (g_rg.z - .25f) / .5f; lvz = lvz < 0 ? 0 : lvz > 1 ? 1 : lvz;   /* 0 = ticks only (zoomed in on one letter), 1 = letter markers only (zoomed out) */
    lvz = 0.f;   /* no floating letters: the arc carries thick lines where each letter starts, and the circle on the left names the letter */
    g_rg.tko = 255.f;
    int ti = 0, cl = -1, cx = S(250);   /* a thick tick where each letter starts, in proportion to the list; each is a small rectangle turned by a fractional angle about the screen centre, so it sits exactly on the arc */
    { int kc = rg_kof(g_rg.frac); if(kc < 0) kc = 0; if(kc >= g_rg.n) kc = g_rg.n - 1; if(g_rg.n){ char ch[2]; letter_of(g_rg.title(kc), ch); cl = ch[0] == '#' ? 26 : ch[0] - 'A'; } }
    int cir_on = 0; float cir_a = 0;
    for(int l = 0; l < 27 && ti < 40; l++){
        if(g_rg.lst[l] < 0 || !g_rg.big || g_rg.n < 100) continue; float u = (rg_fk(g_rg.lst[l]) - lo) / g_rg.w; if(u < 0 || u > 1) continue;   /* a letter only gets a tick once it holds more than 50 */
        float a = -half + 2 * half * u; int cur = (l == cl), rin = S(cur ? 209 : 225), rout = S(243), len = rout - rin, h = S(5); lv_obj_t *t = g_rg.tk[ti];
        g_rg.tu[ti] = u; g_rg.tang[ti] = a; g_rg.trin[ti] = rin; g_rg.tlen[ti] = len; g_rg.thh = h; (void)cx; lv_obj_set_style_opa(t, 255, 0); { uint32_t tr = K_SBTRK; float dd = fabsf(a - ac), ff = 1.f - dd / 70.f; if(ff < .08f) ff = .08f; int ad = (int)(70.f * ff); int rr = (tr >> 16 & 255) + ad, gg = (tr >> 8 & 255) + ad, bb = (tr & 255) + ad; if(rr > 255) rr = 255; if(gg > 255) gg = 255; if(bb > 255) bb = 255; lv_obj_set_style_bg_color(t, cur ? C(K_LIGHT) : C((uint32_t)(rr << 16 | gg << 8 | bb)), 0); }   /* the other ticks: a touch brighter than the arc itself */ if(cur) lv_obj_move_foreground(t);   /* dim ticks are a solid grey, not see-through, so bunched ones never show each other; only the whole layer fades */
        if(cur){ cir_on = 1; cir_a = a; }
        lv_obj_remove_flag(t, LV_OBJ_FLAG_HIDDEN); ti++;
    }
    for(int i = ti; i < 40; i++) lv_obj_add_flag(g_rg.tk[i], LV_OBJ_FLAG_HIDDEN);
    g_rg.tn = ti;
    if(g_rg.cir){   /* the letter, small, in an outlined circle at the inner end of the tick you are on */
        if(0 && cir_on){ float qx, qy; rg_pt(cir_a, 194.f, &qx, &qy); int d = S(28); lv_obj_set_pos(g_rg.cir, S(qx) - d / 2, S(qy) - d / 2); lv_obj_remove_flag(g_rg.cir, LV_OBJ_FLAG_HIDDEN);
            if(cl >= 0 && cl != g_rg.cil_l){ char sl[2] = { cl == 26 ? '#' : (char)('A' + cl), 0 }; lv_label_set_text(g_rg.cil, sl); g_rg.cil_l = cl; } }
        else lv_obj_add_flag(g_rg.cir, LV_OBJ_FLAG_HIDDEN); }
    for(int l = 0; l < 27; l++){
        g_rg.lbo[l] = 0; if(g_rg.lst[l] < 0 || lvz <= 0) continue;
        float u = (rg_fk(g_rg.lst[l]) - lo) / g_rg.w; if(u < 0 || u > 1) continue;
        float a = -half + 2 * half * u, x, y; rg_pt(a, 202.f, &x, &y); lv_obj_set_pos(g_rg.lab[l], S(x - 10), S(y - 9)); g_rg.lbo[l] = 255.f * lvz;
    }
    for(int i = 0; i < 2; i++){ float ex, ey, ea = (i ? half : -half) + (i ? 1.5f : -1.5f); rg_pt(ea, 229.5f, &ex, &ey); int w = S(27), h = S(9); lv_obj_t *e = g_rg.en[i];   /* a bar across the arc, turned with it, its outer edge flush with the arc's outer edge */
        lv_obj_set_style_bg_color(e, C(K_SBTHM), 0); (void)w; (void)h; g_rg.eang[i] = ea; g_rg.ecx[i] = S(ex); g_rg.ecy[i] = S(ey); }
    rg_place(1.f); rg_mkplace();
    rg_opa();
    float px, py; rg_pt(ac, 230.f, &px, &py); g_rg.thx = px; g_rg.thy = py;   /* the line ends on the thumb */
    float by = 250.f, bx = 46.f - (1.f - g_rg.t) * 100.f;   /* the letter sits in a circle on the left edge, level with the middle of the screen, and slides in from off the left side */
    int kt = rg_kof(g_rg.frac); if(kt < 0) kt = 0; if(kt >= g_rg.n) kt = g_rg.n - 1;
    if(g_rg.n){ char l[2]; letter_of(g_rg.title(kt), l); if(strcmp(lv_label_get_text(g_rg.pl), l)){ lv_label_set_text(g_rg.pl, l); pulse(g_rg.pill, 38); }
        int cli = l[0] == '#' ? 26 : l[0] - 'A'; g_rg.pk = (cli >= 0 && cli < 27 && g_rg.lst[cli] >= 0) ? 1.f : 0.f; }
    (void)bx; (void)by;   /* the bubble's position comes from its spring (rg_pill_tick) */   /* on the line from the middle of the screen to the thumb, well inside the finger */
    float tx, ty; rg_pt(ac, 236.f, &tx, &ty); (void)tx; (void)ty;
    g_rg.lp[1] = (lv_point_precise_t){ S(px), S(py) };
}
static void rg_refresh(void);
static void rg_fade(void *o, int32_t v){   /* 0..255: the track opens, the finger ring / line / pill show, the island and mini player step out of the way */
    (void)o; g_rg.t = v / 255.f;
    if(g_rg.dot && lv_obj_is_valid(g_rg.dot)){ lv_obj_set_style_opa(g_rg.dot, v, 0); lv_obj_set_style_opa(g_rg.ln, v, 0); lv_obj_set_style_opa(g_rg.pill, (int)(v * (g_rg.pk > .5f ? 1.f : 0.f)), 0); if(g_rg.ln2) lv_obj_set_style_opa(g_rg.ln2, (int)(v * 2 / 5 * (g_rg.pk > .5f ? 1.f : 0.f)), 0); if(g_rg.shd) lv_obj_set_style_opa(g_rg.shd, v, 0); }
    rg_refresh();
}
static void rg_refresh(void){
    { float f = g_rg.big ? (g_rg.te - .15f) / .15f : 0.f; if(f < 0) f = 0; if(f > 1) f = 1;   /* the islands step aside only for a big arc, and come back once it has cleared them */
      int up = -(int)lrintf(S(130) * f), dn = -up;
      for(int i = 0; i < 8; i++){ lv_obj_t *c = g_isls[i].p; if(c && lv_obj_is_valid(c)) lv_obj_set_style_translate_y(c, up, 0); c = g_minis[i].p; if(c && lv_obj_is_valid(c)) lv_obj_set_style_translate_y(c, dn, 0); }
      for(int i = 0; i < g_isl_nk; i++){ lv_obj_t *c = g_isl_kid[i]; if(c && lv_obj_is_valid(c)) lv_obj_set_style_translate_y(c, up, 0); } }
    if(g_rg.sc && g_rg.on) rg_vis();
    else if(g_rg.sc){
        rg_follow(); rg_opa();
        if(g_rg.sb->thm && g_rg.sb->trk){   /* released: the track and the thumb shrink smoothly back to the short bar where the list now is */
            float half = rg_half(), L0 = 12.f, Le = g_rg.sb->tl > 0 ? g_rg.sb->tl : 12.f, fe = g_rg.frac;
            float ae = -28.f + (56.f - Le) * fe + Le / 2, ac = ae + (g_rg.ac - ae) * g_rg.te, Lt = Le + (L0 - Le) * g_rg.te;
            float a1 = ac - Lt / 2, a2 = ac + Lt / 2; int s1 = (int)lrintf(a1 < 0 ? 360 + a1 : a1) % 360, s2 = (int)lrintf(a2 < 0 ? 360 + a2 : a2) % 360;
            lv_arc_set_bg_angles(g_rg.sb->thm, s1, s2);
            rg_trk_ang((int)lrintf(-half < 0 ? 360 - half : -half) % 360, (int)lrintf(half) % 360);
            if(g_rg.te == 0.f && g_rg.t == 0.f){ rg_trk_ang(332, 28); sb_set(g_rg.sb, fe, g_rg.view); }
        } }
}
static void rg_geo(void *o, int32_t v){ (void)o; g_rg.te = v / 1000.f; rg_refresh(); }
static void rg_run(int to){
    { lv_anim_delete(&g_rg, rg_geo); lv_anim_t g; lv_anim_init(&g); lv_anim_set_var(&g, &g_rg); lv_anim_set_exec_cb(&g, rg_geo); lv_anim_set_values(&g, (int)lrintf(g_rg.te * 1000.f), to ? 1000 : 0); lv_anim_set_duration(&g, to ? 1000 : (g_rg.H > 90.f ? 1150 : g_rg.H > 60.f ? 900 : 700)); lv_anim_set_path_cb(&g, to ? rg_spring : rg_spring2);   /* a long arc takes its time to come back */ lv_anim_start(&g); }   /* the arc springs a little past its size, then settles */
    lv_anim_delete(&g_rg, rg_fade); lv_anim_t a; lv_anim_init(&a); lv_anim_set_var(&a, &g_rg); lv_anim_set_exec_cb(&a, rg_fade);
    lv_anim_set_values(&a, (int)lrintf(g_rg.t * 255.f), to); lv_anim_set_duration(&a, to ? 190 : 260); lv_anim_set_path_cb(&a, lv_anim_path_ease_out); lv_anim_start(&a);
    if(g_rg.sb->thm){ lv_anim_delete(g_rg.sb->thm, thm_exec); lv_anim_t b; lv_anim_init(&b); lv_anim_set_var(&b, g_rg.sb->thm); lv_anim_set_exec_cb(&b, thm_exec);
        lv_anim_set_values(&b, lv_obj_get_style_arc_width(g_rg.sb->thm, LV_PART_MAIN), to ? S(28) : S(16)); lv_anim_set_duration(&b, 170); lv_anim_set_path_cb(&b, lv_anim_path_ease_out); lv_anim_start(&b); }
}
static void rg_ev(lv_event_t *e){
    lv_event_code_t c = lv_event_get_code(e); lv_indev_t *in = lv_indev_active(); if(!in || !g_rg.sc || !g_rg.dot) return;
    if(c == LV_EVENT_RELEASED || c == LV_EVENT_PRESS_LOST){
        if(!g_rg.on) return; g_rg.on = 0; if(g_rg.sb && g_rg.sb->trk) lv_obj_set_style_arc_opa(g_rg.sb->trk, 127, LV_PART_MAIN);
        rg_run(0); mk_drop_start();
        int mx = g_rg.mx > 2 ? g_rg.mx : 1; g_rg.frac = lv_obj_get_scroll_y(g_rg.sc) / (float)mx;
        return; }
    if(c != LV_EVENT_PRESSED && c != LV_EVENT_PRESSING) return;
    lv_point_t p; lv_indev_get_point(in, &p);
    int mx = (int)lv_obj_get_scroll_bottom(g_rg.sc) + (int)lv_obj_get_scroll_y(g_rg.sc); if(mx <= 2) return;
    float raw = rg_ang_raw(p), hh = g_rg.H;
    if(c == LV_EVENT_PRESSED || fabsf(raw) <= hh) g_rg.side = raw < 0 ? -1 : 1;   /* inside the arc the thumb is exactly where the line from the centre through the finger crosses it; past an end it waits at that end */
    float ang = fabsf(raw) <= hh ? raw : g_rg.side * hh, u = (ang + hh) / (2.f * hh);
    uint32_t now = lv_tick_get();
    if(c == LV_EVENT_PRESSED){
        g_rg.on = 1; g_thr.n = 0; lv_anim_delete(NULL, thr_exec); if(g_rg.sb && g_rg.sb->trk) lv_obj_set_style_arc_opa(g_rg.sb->trk, 255, LV_PART_MAIN);
        g_rg.fx = g_rg.ffx = p.x / 0.72f; g_rg.fy = g_rg.ffy = p.y / 0.72f; g_rg.fvx = g_rg.fvy = 0; g_rg.pvx = g_rg.pvy = 0; g_rg.pxs = g_rg.fx - 160.f; g_rg.pys = g_rg.fy - 37.f; g_rg.pt = now; if(!g_rg.ptm) g_rg.ptm = lv_timer_create(rg_pill_tick, 16, NULL); g_rg.mx = mx; g_rg.v = 0; g_rg.travel = 0; g_rg.pms = now; g_rg.lastraw = raw; g_rg.lastms = now; g_rg.u = u;
        g_rg.frac = lv_obj_get_scroll_y(g_rg.sc) / (float)mx; g_rg.mku = g_rg.frac; { float Le = g_rg.sb->tl > 0 ? g_rg.sb->tl : 12.f; g_rg.mkae = -28.f + (56.f - Le) * g_rg.frac + Le / 2; } g_rg.mkt0 = now; { int kc = rg_kof(g_rg.frac); if(kc < 0) kc = 0; if(kc >= g_rg.n) kc = g_rg.n - 1; if(g_rg.n && g_rg.mkl){ char ch[2]; letter_of(g_rg.title(kc), ch); lv_label_set_text(g_rg.mkl, ch); if(g_rg.mkl2) lv_label_set_text(g_rg.mkl2, ch); } } if(g_rg.mkc) lv_obj_set_style_opa_layered(g_rg.mkc, g_rg.big ? 255 : 0, 0);   /* remember where the list was */
        for(int l = 0; l < 27; l++){ g_rg.lst[l] = -1; g_rg.lend[l] = -1; }
        for(int k = 0; k < g_rg.n; k++){ char ch[2]; letter_of(g_rg.title(k), ch); int l = ch[0] == '#' ? 26 : ch[0] - 'A'; if(l >= 0 && l < 27){ if(g_rg.lst[l] < 0) g_rg.lst[l] = k; g_rg.lend[l] = k; } }
        { int kc = rg_kof(g_rg.frac); if(kc < 0) kc = 0; if(kc >= g_rg.n) kc = g_rg.n - 1; char ch[2]; letter_of(g_rg.title(kc), ch); g_rg.L = ch[0] == '#' ? 26 : ch[0] - 'A'; if(g_rg.L < 0 || g_rg.L > 26) g_rg.L = 0; }
        g_rg.z = 1;   /* no speed zoom: the track is always the whole list, A at the top, Z at the bottom */
        lv_obj_move_foreground(g_rg.ln); lv_obj_move_foreground(g_rg.ln2); lv_obj_move_foreground(g_rg.dot); lv_obj_move_foreground(g_rg.en[0]); lv_obj_move_foreground(g_rg.en[1]); lv_obj_move_foreground(g_rg.sb->thm); lv_obj_move_foreground(g_rg.pill); if(g_rg.cnt) lv_obj_move_foreground(g_rg.cnt); g_rg.pnk = 1.f; lv_anim_delete(&g_rg, mk_drop_exec); mk_pop_start(); rg_run(255);   /* the letter bubble is above everything, the thumb above the line and the end marks */   /* the thumb sits above the line and the end marks, so the line seems to tuck under it */
    }
    uint32_t dt = now - g_rg.lastms; if(dt < 1) dt = 1;
    float d = raw - g_rg.lastraw; if(d > 180.f) d -= 360.f; if(d < -180.f) d += 360.f;
    if(c == LV_EVENT_PRESSING){ float inst = fabsf(d) / dt * 1000.f; float kk = 1.f - powf(.75f, dt / 33.f); g_rg.v += (inst - g_rg.v) * kk; }   /* deg/s, smoothed */
    g_rg.travel += fabsf(d); g_rg.lastraw = raw; g_rg.lastms = now; g_rg.u = u;
    /* zoom: slow = the window is the letter you are in (its first song at the top, its last at the bottom); fast = the whole list, A at the top, Z at the bottom */
    float lo_l = 0, hi_l = 1;
    { int a0 = g_rg.lst[g_rg.L], a1 = g_rg.lend[g_rg.L]; if(a0 < 0){ a0 = 0; a1 = g_rg.n - 1; }
      float f0 = rg_fk(a0), f1 = rg_fk(a1), mn = 12.f * g_rg.rh / g_rg.mx; if(f1 - f0 < mn){ float m = (f0 + f1) / 2; f0 = m - mn / 2; f1 = m + mn / 2; }
      lo_l = f0 < 0 ? 0 : f0; hi_l = f1 > 1.f ? 1.f : f1; }
    if(g_rg.z > .92f){ int kc = rg_kof(g_rg.frac); if(kc < 0) kc = 0; if(kc >= g_rg.n) kc = g_rg.n - 1; char ch[2]; letter_of(g_rg.title(kc), ch); int l = ch[0] == '#' ? 26 : ch[0] - 'A'; if(l >= 0 && l < 27) g_rg.L = l; }   /* fully zoomed out: the letter follows the list, then it is locked once you slow down */
    { float wl = hi_l - lo_l; if(wl < .002f) wl = .002f; g_rg.w = expf((1.f - g_rg.z) * logf(wl)); if(g_rg.w > 1.f) g_rg.w = 1.f;
      g_rg.c = (lo_l + hi_l) / 2 * (1.f - g_rg.z) + .5f * g_rg.z; if(g_rg.c < g_rg.w / 2) g_rg.c = g_rg.w / 2; if(g_rg.c > 1 - g_rg.w / 2) g_rg.c = 1 - g_rg.w / 2; }
    g_rg.frac = g_rg.c + (u - .5f) * g_rg.w; if(g_rg.frac < 0) g_rg.frac = 0; if(g_rg.frac > 1) g_rg.frac = 1;
    lv_obj_scroll_to_y(g_rg.sc, (int)(g_rg.frac * g_rg.mx), LV_ANIM_OFF);
    g_rg.fx = p.x / 0.72f; g_rg.fy = p.y / 0.72f; rg_vis();
    float fx = p.x / 0.72f, fy = p.y / 0.72f; lv_obj_set_pos(g_rg.dot, S(fx - 20), S(fy - 20));
    g_rg.lp[0] = (lv_point_precise_t){ S(fx), S(fy) }; lv_line_set_points(g_rg.ln, g_rg.lp, 2);
}
static void rg_make(lv_obj_t *root, lv_obj_t *z, lv_obj_t *sc, sb_t *sb, int n, int rh, int hh, float vh, float view, const char *(*title)(int), float tot){
    memset(&g_rg, 0, sizeof g_rg); g_rg.sc = sc; g_rg.sb = sb; g_rg.n = n; g_rg.rh = rh; g_rg.hh = hh; g_rg.vh = vh; g_rg.view = view; g_rg.title = title;
    g_rg.H = tot / 2; g_rg.big = g_rg.H > 18.f;   /* only a list long enough to open the arc moves the islands and shows the pin */   /* the open angle grows with the list */
    g_rg.tkc = lv_obj_create(root); lv_obj_remove_style_all(g_rg.tkc); lv_obj_set_size(g_rg.tkc, S(500), S(500)); lv_obj_set_pos(g_rg.tkc, 0, 0); lv_obj_remove_flag(g_rg.tkc, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE); lv_obj_set_style_opa_layered(g_rg.tkc, 0, 0);
    for(int i = 0; i < 40; i++){ lv_obj_t *t = R_(g_rg.tkc, 0, 0, 18, 5, 0, K_LIGHT, LV_OPA_COVER); g_rg.tk[i] = t; lv_obj_remove_flag(t, LV_OBJ_FLAG_CLICKABLE); lv_obj_add_flag(t, LV_OBJ_FLAG_HIDDEN); }
    g_rg.mkc = lv_obj_create(g_rg.tkc); lv_obj_remove_style_all(g_rg.mkc); lv_obj_set_size(g_rg.mkc, S(500), S(500)); lv_obj_set_pos(g_rg.mkc, 0, 0); lv_obj_remove_flag(g_rg.mkc, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);   /* the pin is one layer: stem and head fade together */
    g_rg.mk = R_(g_rg.mkc, 0, 0, 30, 3, 0, 0xa0a0a0, LV_OPA_COVER); lv_obj_remove_flag(g_rg.mk, LV_OBJ_FLAG_CLICKABLE); g_rg.mkd = R_(g_rg.mkc, 0, 0, 22, 22, 11, K_LIGHT, LV_OPA_COVER); lv_obj_remove_flag(g_rg.mkd, LV_OBJ_FLAG_CLICKABLE); g_rg.mkl = T_(g_rg.mkd, "A", 13, 700, K_INK, LV_OPA_COVER, 0, 2, 22, 16, LV_TEXT_ALIGN_CENTER); g_rg.mkl2 = T_(g_rg.mkd, "A", 13, 700, K_INK, LV_OPA_COVER, 0.7f, 2, 22, 16, LV_TEXT_ALIGN_CENTER); lv_obj_set_style_transform_pivot_x(g_rg.mkd, S(11), 0); lv_obj_set_style_transform_pivot_y(g_rg.mkd, S(11), 0);   /* a second copy a pixel over: bolder */   /* the head is never turned, so its letter always reads upright */
    g_rg.cir = R_(g_rg.tkc, 0, 0, 28, 28, 14, K_LIGHT, 0); lv_obj_remove_flag(g_rg.cir, LV_OBJ_FLAG_CLICKABLE); lv_obj_set_style_border_width(g_rg.cir, S(2), 0); lv_obj_set_style_border_color(g_rg.cir, C(K_LIGHT), 0); lv_obj_set_style_border_opa(g_rg.cir, LV_OPA_COVER, 0); lv_obj_add_flag(g_rg.cir, LV_OBJ_FLAG_HIDDEN);
    g_rg.cil = T_(g_rg.cir, "A", 14, 700, K_LIGHT, LV_OPA_COVER, 0, 2, 24, 18, LV_TEXT_ALIGN_CENTER); g_rg.cil_l = 0;
    for(int l = 0; l < 27; l++){ char s[2] = { l == 26 ? '#' : (char)('A' + l), 0 }; g_rg.lab[l] = T_(root, s, 14, 700, K_LIGHT, LV_OPA_COVER, 0, 0, 20, 18, LV_TEXT_ALIGN_CENTER); lv_obj_remove_flag(g_rg.lab[l], LV_OBJ_FLAG_CLICKABLE); lv_obj_set_style_opa(g_rg.lab[l], 0, 0); }
    for(int i = 0; i < 2; i++){ g_rg.en[i] = R_(root, 0, 0, 27, 9, 0, 0xffffff, LV_OPA_COVER); lv_obj_remove_flag(g_rg.en[i], LV_OBJ_FLAG_CLICKABLE); lv_obj_set_style_opa(g_rg.en[i], 0, 0); }   /* white circles cap the two ends of the opened arc */
    g_rg.ln = lv_line_create(root); lv_obj_remove_flag(g_rg.ln, LV_OBJ_FLAG_CLICKABLE); lv_obj_set_pos(g_rg.ln, 0, 0);
    lv_obj_set_style_line_width(g_rg.ln, S(5), 0); lv_obj_set_style_line_color(g_rg.ln, C(K_LIGHT), 0); lv_obj_set_style_line_rounded(g_rg.ln, true, 0);
    g_rg.lp[0] = g_rg.lp[1] = (lv_point_precise_t){ 0, 0 }; lv_line_set_points(g_rg.ln, g_rg.lp, 2);
    g_rg.shd = lv_arc_create(root); lv_obj_remove_style_all(g_rg.shd); lv_obj_set_size(g_rg.shd, S(492), S(492)); lv_obj_set_pos(g_rg.shd, S(250) - S(492) / 2, S(250) - S(492) / 2); lv_arc_set_rotation(g_rg.shd, 0); lv_arc_set_range(g_rg.shd, 0, 1); lv_arc_set_value(g_rg.shd, 0);
    lv_obj_set_style_arc_width(g_rg.shd, S(20), LV_PART_MAIN); lv_obj_set_style_arc_rounded(g_rg.shd, true, LV_PART_MAIN); lv_obj_set_style_arc_color(g_rg.shd, C(0x000000), LV_PART_MAIN); lv_obj_set_style_arc_opa(g_rg.shd, 120, LV_PART_MAIN); lv_obj_remove_flag(g_rg.shd, LV_OBJ_FLAG_CLICKABLE); lv_obj_set_style_opa(g_rg.shd, 0, 0); lv_arc_set_bg_angles(g_rg.shd, 332, 28);
    lv_obj_move_to_index(g_rg.shd, lv_obj_get_index(sb->trk));   /* just under the track: a thin dark edge hugging the arc */
    g_rg.cnt = T_(root, "", 26, 700, K_LIGHT, LV_OPA_COVER, 170, 436, 160, 36, LV_TEXT_ALIGN_CENTER); lv_obj_set_style_bg_color(g_rg.cnt, C(0x000000), 0); lv_obj_set_style_bg_opa(g_rg.cnt, 77, 0); lv_obj_set_style_radius(g_rg.cnt, S(5), 0); lv_obj_set_style_pad_hor(g_rg.cnt, S(9), 0); lv_obj_set_style_pad_ver(g_rg.cnt, S(2), 0); lv_obj_set_style_pad_bottom(g_rg.cnt, S(5), 0); lv_obj_set_width(g_rg.cnt, LV_SIZE_CONTENT); lv_obj_set_height(g_rg.cnt, LV_SIZE_CONTENT); lv_obj_remove_flag(g_rg.cnt, LV_OBJ_FLAG_CLICKABLE); lv_obj_set_style_opa(g_rg.cnt, 0, 0);   /* where the bottom island sits: your place among this letter's songs, shown while you scrub fast */
    if(g_cnt_tm) lv_timer_delete(g_cnt_tm); g_cnt_tm = lv_timer_create(cnt_tick, 50, NULL);
    g_rg.ln2 = lv_line_create(root); lv_obj_remove_flag(g_rg.ln2, LV_OBJ_FLAG_CLICKABLE); lv_obj_set_pos(g_rg.ln2, 0, 0); lv_obj_set_style_line_width(g_rg.ln2, S(4), 0); lv_obj_set_style_line_color(g_rg.ln2, C(K_LIGHT), 0); lv_obj_set_style_line_rounded(g_rg.ln2, true, 0); lv_obj_set_style_opa(g_rg.ln2, 0, 0);
    g_rg.lp2[0] = g_rg.lp2[1] = (lv_point_precise_t){ 0, 0 }; lv_line_set_points(g_rg.ln2, g_rg.lp2, 2);
    g_rg.pill = R_(root, 0, 0, 84, 74, 37, K_LIGHT, LV_OPA_COVER); lv_obj_remove_flag(g_rg.pill, LV_OBJ_FLAG_CLICKABLE);
    g_rg.pl = T_(g_rg.pill, "A", 46, 700, K_INK, LV_OPA_COVER, 0, 0, 84, 74, LV_TEXT_ALIGN_CENTER);
    g_rg.dot = R_(root, 0, 0, 40, 40, 20, K_LIGHT, 150); lv_obj_remove_flag(g_rg.dot, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_border_width(g_rg.dot, S(3), 0); lv_obj_set_style_border_color(g_rg.dot, C(K_LIGHT), 0);
    lv_obj_set_style_opa(g_rg.dot, 0, 0); lv_obj_set_style_opa(g_rg.ln, 0, 0); lv_obj_set_style_opa(g_rg.pill, 0, 0);
    lv_obj_add_event_cb(z, rg_ev, LV_EVENT_ALL, NULL);
}
static void rg_reset_ui(void){   /* the ring's screen is going away: stop its animations and put the islands back */
    lv_anim_delete(&g_rg, rg_fade); lv_anim_delete(&g_rg, rg_geo);
    for(int i = 0; i < 8; i++){ if(g_isls[i].p && lv_obj_is_valid(g_isls[i].p)){ lv_obj_set_style_opa(g_isls[i].p, 255, 0); lv_obj_set_style_translate_y(g_isls[i].p, 0, 0); } if(g_minis[i].p && lv_obj_is_valid(g_minis[i].p)){ lv_obj_set_style_opa(g_minis[i].p, 255, 0); lv_obj_set_style_translate_y(g_minis[i].p, 0, 0); } }
    for(int i = 0; i < g_isl_nk; i++){ lv_obj_t *c = g_isl_kid[i]; if(c && lv_obj_is_valid(c)){ lv_obj_set_style_opa(c, 255, 0); lv_obj_set_style_translate_y(c, 0, 0); } }
    memset(&g_rg, 0, sizeof g_rg);
}
static void genres_ring_del(lv_event_t *e){ if(g_rg.sc == lv_event_get_target(e)) rg_reset_ui(); }
static const char *rg_genre_title(int k){ return alist_name(k); }
static void genres_ring(lv_obj_t *root, lv_obj_t *sc, lv_obj_t *zone){   /* the same ring on Genres: a short list opens a short arc, never shorter than the stock bar */
    memset(&g_rg, 0, sizeof g_rg); lv_obj_remove_event_cb(zone, sbz_ev);
    float tot = 56.f + 194.f * fminf(1.f, g_an * 100.f / (2000.f * 70.f)); if(tot < 56.f) tot = 56.f;
    rg_make(root, zone, sc, &g_asb, g_an, 100, 0, 160.f, g_aview, rg_genre_title, tot);
    lv_obj_add_event_cb(sc, genres_ring_del, LV_EVENT_DELETE, NULL);
}
static void songs_build(lv_obj_t *root){
    int n = D->n_dial; if(n > DIAL_MAX) n = DIAL_MAX;
    g_sn = D->n_songs < SL_MAX ? D->n_songs : SL_MAX;
    for(int k = 0; k < g_sn; k++) g_sord[k] = k;
    qsort(g_sord, g_sn, sizeof(int), song_cmp);
    memset(g_srow, 0, sizeof g_srow); memset(g_ssk, 0, sizeof g_ssk); g_sblo = 1 << 30; g_sbhi = -1; memset(g_dtile, 0, sizeof g_dtile); memset(g_sdot, 0, sizeof g_sdot); 
    lv_obj_t *sc = scroller(root, 76, 370, LV_DIR_VER); g_ssc = sc; hint_arm(H_SONGQ, sc, HK_ROW, S(18) + 11); g_spage = -1; g_sbar = NULL; fade_make(root, &g_sfd, u2r()->bg); g_sfd.top = 76;
    T_(sc, tr("Speed Dial"), 30, 700, K_LIGHT, LV_OPA_COVER, 86, 5, 330, 40, LV_TEXT_ALIGN_LEFT);   /* the title scrolls away with the dial and the songs */
    lv_obj_add_event_cb(sc, ssc_del, LV_EVENT_DELETE, NULL);
    int np = (n + 5) / 6; g_snp = np; g_dn_ = n;
    lv_obj_t *dsc = lv_obj_create(sc); lv_obj_remove_style_all(dsc); g_dsc = dsc; hint_arm(H_DIAL, dsc, HK_SCROLLX, S(70));
    lv_obj_set_pos(dsc, S(40), S(54)); lv_obj_set_size(dsc, S(460) - S(40), S(276));
    lv_obj_set_scroll_dir(dsc, LV_DIR_HOR); lv_obj_set_scrollbar_mode(dsc, LV_SCROLLBAR_MODE_OFF);
    lv_obj_add_flag(dsc, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLL_MOMENTUM); lv_obj_clear_flag(dsc, LV_OBJ_FLAG_SCROLL_CHAIN_HOR);
        lv_obj_clear_flag(dsc, LV_OBJ_FLAG_SCROLL_MOMENTUM); lv_obj_add_event_cb(dsc, dial_page_ev, LV_EVENT_ALL, NULL);   /* no coasting: a release always lands on the next / previous page of 6, or back on this one */
    lv_obj_t *dend = R_(dsc, np * 420 - 4, 0, 4, 10, 0, 0, LV_OPA_TRANSP); lv_obj_remove_flag(dend, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(dsc, dsc_del, LV_EVENT_DELETE, NULL);
    dial_sync();
    lv_obj_add_event_cb(dsc, dial_scroll_cb, LV_EVENT_SCROLL, NULL);
    if(np > 1){                                                          /* page dots, centred under the dial (a bar once there are too many pages) */
        { int nd = np < DOTS_MAX ? np : DOTS_MAX; float w = nd * 6 + (nd - 1) * 7, x0 = 250 - w / 2;
          g_sdy = 325;   /* just under the second row, clear of the mini player (it starts at 400 css) */
          g_nobind = 1; for(int i = 0; i < nd; i++){ g_sdot[i] = R_(sc, x0 + i * 13, g_sdy, 6, 6, -1, i == 0 ? K_LIGHT : u2r()->line, LV_OPA_COVER); } g_nobind = 0; }
        g_spage = -1; dial_dots();
    }
    T_(sc, tr("All songs"), 26, 700, 0xffffff, LV_OPA_COVER, 76, 348, 300, 30, LV_TEXT_ALIGN_LEFT);   /* the same header style as "Top songs" / "Albums" on an artist page */
    R_(sc, 0, SL_HH + g_sn * SL_H + 90, 4, 4, 0, 0, LV_OPA_TRANSP);
    g_sview = fmaxf(.1f, fminf(1.f, 370.f / fmaxf(370.f, SL_HH + g_sn * SL_H)));
    memset(&g_ssb, 0, sizeof g_ssb); sb_make(root, &g_ssb); { lv_obj_t *zz = sb_zone(root, sc); memset(&g_rg, 0, sizeof g_rg); if(g_sn > 120){ lv_obj_remove_event_cb(zz, sbz_ev); float tot = g_sn <= 300 ? 40.f + 70.f * (g_sn - 120) / 180.f : 110.f + 140.f * (g_sn - 300) / 1700.f; if(tot > 320.f) tot = 320.f; rg_make(root, zz, sc, &g_ssb, g_sn, SL_H, SL_HH, 185.f, g_sview, rg_song_title, tot); } }   /* the ring only on a big library; a short one keeps the plain bar */ sb_set(&g_ssb, 0, g_sview);
    lv_obj_remove_flag(sc, LV_OBJ_FLAG_SCROLL_MOMENTUM); memset(&g_thr, 0, sizeof g_thr);
    lv_obj_add_event_cb(sc, ssc_scroll_cb, LV_EVENT_SCROLL, NULL); lv_obj_add_event_cb(sc, ssc_press_cb, LV_EVENT_PRESSED, NULL); lv_obj_add_event_cb(sc, ssc_end_cb, LV_EVENT_SCROLL_END, NULL);
    ssc_sync();
}
static void hub_build(void){
    lv_obj_t *root = g_hroot;
    lv_anim_delete(&g_fd, flow_anim_cb);                       /* the canvas and labels it drives are about to be destroyed */
    g_fcv = g_ft = g_fa = NULL;
    lv_obj_remove_event_cb_with_user_data(root, flow_ev, NULL);
    lv_obj_clean(root);
    uint32_t bg = u2r()->bg;
    root_bg(root, bg); ground_fx_s(root, "home");
    u2_island(root, 1);
    if(g_tab < 3) tabs(root, g_tab, tab_cb);
    /* tab 3 is the Songs page, which the main menu opens on its own: its "Speed Dial" title is the first thing inside its scroller (songs_build) */
    if(!D || (g_tab == 0 ? D->n_albums : g_tab == 1 ? D->n_artists : g_tab == 2 ? D->n_genres : D->n_dial) <= 0){
        g_fcv = g_ft = g_fa = NULL;
        T_(root, tr("No music yet"), 30, 700, K_LIGHT, LV_OPA_COVER, 50, 230, 400, 38, LV_TEXT_ALIGN_CENTER);
        T_(root, tr("Add songs, then rescan"), 21, 500, K_MUTE, LV_OPA_COVER, 50, 274, 400, 28, LV_TEXT_ALIGN_CENTER);
        u2_mini(root);
        return;
    }
    if(g_tab == 0){
        g_fshown = -1;
        g_fcv = lv_canvas_create(root); lv_obj_add_event_cb(g_fcv, fcv_del, LV_EVENT_DELETE, NULL); lv_canvas_set_buffer(g_fcv, g_fbuf, FW, FH, LV_COLOR_FORMAT_ARGB8888);
        lv_obj_set_pos(g_fcv, 0, S(126));
        g_ft = T_(root, "", 46, 700, K_LIGHT, LV_OPA_COVER, 50, 363, 400, 62, LV_TEXT_ALIGN_CENTER);
        g_fa = T_(root, "", 26, 500, K_MUTE, LV_OPA_COVER, 50, 437, 400, 26, LV_TEXT_ALIGN_CENTER);
        if(g_fd.v > D->n_albums) g_fd.v = D->n_albums;
        g_fd.v = roundf(g_fd.v); g_fd.moved = 0; mouse_release(M_FLOW, &g_fd);   /* leaving mid-scroll must not freeze the carousel between two covers: it always opens settled on one */
        flow_layout();
        lv_obj_add_flag(root, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_clear_flag(root, LV_OBJ_FLAG_GESTURE_BUBBLE);
        lv_obj_add_event_cb(root, flow_ev, LV_EVENT_ALL, NULL);
    } else if(g_tab == 1){ artists_build(root); u2_mini(root); }
    else if(g_tab == 2){ genres_build(root); u2_mini(root); }
    else { songs_build(root); u2_mini(root); }
}
void u2_hub_refresh(void){ if(g_hroot) hub_build(); }
void u2_hub_create(lv_obj_t *root, int tab){ g_hroot = root; g_tab = tab; hub_build(); }

/* ---- now playing --------------------------------------------------------------------------------------------- */
/* g_nroot is declared above, with the pause flash */
static void now_build(void); static int g_ndark;
static lv_obj_t *g_nart; static const void *g_nbase;
/* Spinning cover. LVGL's own image transform costs 19-52 ms a frame on the Disc, so (like the stock vinyl saver) the cover is turned by a
 * fixed-point bilinear loop into a second 360x360 buffer, only over the round screen's span (~6 ms), and shown as-is. 30 fps,
 * the angle comes from the clock so a dropped frame never changes the speed. */
#define NW 360
#define NREV_MS 36000   /* 10 deg/s: a full turn every 36 s */
static lv_timer_t *g_nspin; static int g_nang;   /* g_nang: the disc's angle in tenths of a degree, as last drawn */
static uint8_t *g_nout; static lv_image_dsc_t g_nodsc; static const void *g_nsrc;
static int nsrc_ok(const void *s){
    if(!s) return 0; const lv_image_dsc_t *d = s;
    return d->header.w == NW && d->header.h == NW && (d->header.cf == LV_COLOR_FORMAT_ARGB8888 || d->header.cf == LV_COLOR_FORMAT_XRGB8888) && d->data;
}
/* "slight invert" for the transport icons (the prototype's mix-blend difference at 80%): LVGL has no blend modes, so each icon takes the colour the cover under
 * it would invert to - bg*.2 + (255-bg)*.8, from a small patch of the cover as it is drawn now (the spin turns the cover: re-taken on the 1 s tick) */
static inline uint32_t n_px(const uint32_t *src, int st, int x, int y){ if(x < 0) x = 0; else if(x > NW - 1) x = NW - 1; if(y < 0) y = 0; else if(y > NW - 1) y = NW - 1; return src[y * st + x]; }
static inline uint32_t n_lerp(uint32_t a, uint32_t b, uint32_t w){
    uint32_t rb = (((a & 0x00FF00FFu) * (256 - w) + (b & 0x00FF00FFu) * w) >> 8) & 0x00FF00FFu;
    uint32_t ag = ((((a >> 8) & 0x00FF00FFu) * (256 - w) + ((b >> 8) & 0x00FF00FFu) * w)) & 0xFF00FF00u;
    return rb | ag;
}
__attribute__((optimize("O2")))
static void nrot_frame(int tenths){
    if(!g_nout || !nsrc_ok(g_nsrc)) return;
    const lv_image_dsc_t *sd = g_nsrc; const uint32_t *src = (const uint32_t *)sd->data; int st = sd->header.stride ? sd->header.stride / 4 : NW;
    uint32_t *out = (uint32_t *)g_nout;
    double a = (double)tenths * 3.14159265358979 / 1800.0;
    int32_t c = (int32_t)lround(cos(a) * 65536.0), sn = (int32_t)lround(sin(a) * 65536.0);
    const int32_t h = NW / 2;
    for(int y = 0; y < NW; y++){
        int32_t dy = y - h, hw = (int32_t)sqrt((double)(h * h - dy * dy));
        int x0 = h - hw, x1 = h + hw; if(x0 < 0) x0 = 0; if(x1 > NW) x1 = NW;
        int32_t u = (x0 - h) * c + dy * sn + (h << 16), v = -(x0 - h) * sn + dy * c + (h << 16);
        uint32_t *o = out + y * NW;
        for(int x = x0; x < x1; x++, u += c, v -= sn){
            int xi = u >> 16, yi = v >> 16; uint32_t fx = (u >> 8) & 0xFF, fy = (v >> 8) & 0xFF, p00, p10, p01, p11;
            if((unsigned)xi < NW - 1 && (unsigned)yi < NW - 1){ const uint32_t *q = src + yi * st + xi; p00 = q[0]; p10 = q[1]; p01 = q[st]; p11 = q[st + 1]; }
            else { p00 = n_px(src, st, xi, yi); p10 = n_px(src, st, xi + 1, yi); p01 = n_px(src, st, xi, yi + 1); p11 = n_px(src, st, xi + 1, yi + 1); }
            o[x] = n_lerp(n_lerp(p00, p10, fx), n_lerp(p01, p11, fx), fy) | 0xFF000000u;
        }
    }
    lv_image_cache_drop(&g_nodsc);
    if(g_nart) lv_obj_invalidate(g_nart);
}
/* show the rotated buffer instead of the source (the source stays referenced in g_nsrc) */
static int nspin_bind(void){
    if(!g_nart) return 0;
    const void *cur = lv_image_get_src(g_nart);
    if(cur && cur != &g_nodsc) g_nsrc = cur;
    if(!nsrc_ok(g_nsrc)){ if(nsrc_ok(g_nbase)) g_nsrc = g_nbase; else return 0; }
    if(!g_nout) g_nout = calloc(1, (size_t)NW * NW * 4);
    if(!g_nout) return 0;
    memset(&g_nodsc, 0, sizeof g_nodsc); g_nodsc.header.magic = LV_IMAGE_HEADER_MAGIC; g_nodsc.header.cf = LV_COLOR_FORMAT_XRGB8888;   /* opaque: a plain copy for LVGL */
    g_nodsc.header.w = NW; g_nodsc.header.h = NW; g_nodsc.header.stride = NW * 4; g_nodsc.data = g_nout; g_nodsc.data_size = NW * NW * 4;
    nrot_frame(g_nang); lv_image_set_src(g_nart, &g_nodsc); lv_image_set_rotation(g_nart, 0);
    return 1;
}
static void nspin_stop(void){ if(g_nspin){ lv_timer_delete(g_nspin); g_nspin = NULL; } }
static void nspin_update(void);
static void nart_del(lv_event_t *e){ if(g_nart == lv_event_get_target(e)){ g_nart = NULL; nspin_stop(); } }
/* the player's sharp decode arrived / is about to be freed: swap the 360px backdrop between it and the 148px art */
void u2_now_set_hi(const lv_image_dsc_t *d){
    if(!g_nart) return;
    if(g_nspin || lv_image_get_src(g_nart) == &g_nodsc){ g_nsrc = nsrc_ok(d) ? (const void *)d : g_nbase; nrot_frame(g_nang); return; }   /* spinning: the rotator reads the new source */
    if(d) lv_image_set_src(g_nart, d); else if(g_nbase) lv_image_set_src(g_nart, g_nbase);
}
/* ring seek (prototype: a press in the outer band r>=220 css scrubs by angle): a transparent layer behind the controls, so
 * the 4px ring itself never has to be hit; the arc is display-only and is moved under the finger */
static uint32_t g_gest_t;   /* when a Now Playing gesture last saw its finger */
static int g_ngy0 = 200, g_ngx0 = 200, g_nhide; static lv_obj_t *g_nbig; static int lyr_on(void);
static lv_obj_t *g_nseek;
static uint32_t g_nacc;   /* the ring's accent colour (the cover arrives after the screen is built: re-checked about twice a second) */
static uint32_t g_seek_rel; static lv_obj_t *g_narc; static int g_seeking, g_seek_pct, g_sdown, g_shdown; static int g_hold, g_hsup; static float g_hang, g_hpos;
static lv_obj_t *g_nlA, *g_nlB, *g_nclk, *g_nplic, *g_npvic, *g_nnxic; static int g_nsong = -2, g_nplaying = -1, g_nmin = -1, g_nser = -1;
static int g_nplsk;   /* the play button is a theme's joined picture (not the circle + glyph pair): pause / play swaps the whole button */
static int ring_pct(lv_point_t p){
    float dx = p.x - 180.f, dy = p.y - 180.f, a = atan2f(dx, -dy) * 57.2957795f; if(a < 0) a += 360.f;
    int v = (int)(a / 3.6f + 0.5f); return v > 100 ? 100 : v;
}
/* dragging the dot round the ring: 0% and 100% are both at the top, so a finger that crosses the top would jump from one end to the other. It sticks at the end it
 * reached instead (backwards past the start = 0, forwards past the end = 100) until the finger comes back round. */
static int g_rpr = -1, g_rps;
static int ring_drag_pct(lv_point_t p){
    int raw = ring_pct(p), v = raw; if(raw >= 100) raw = 0;   /* 100 is the top as well */
    if(g_rpr < 0){ g_rpr = raw; g_rps = 0; return v; }
    if(g_rps == 1){ if(raw > 50) v = 0; else g_rps = 0; }
    else if(g_rps == 2){ if(raw < 50) v = 100; else g_rps = 0; }
    else if(raw - g_rpr > 50){ g_rps = 1; v = 0; }
    else if(g_rpr - raw > 50){ g_rps = 2; v = 100; }
    g_rpr = raw; return v;
}
static void nfade_exec(void *o, int32_t v){ lv_obj_set_style_opa((lv_obj_t *)o, (lv_opa_t)v, 0); }
/* the art-mode lyrics layer fades as ONE picture (rendered together, then blended), so overlapping strokes (the wavy loading lines, the lyric glyphs) never show through each other */
static void nfade_grp_exec(void *o, int32_t v){ lv_obj_set_style_opa_layered((lv_obj_t *)o, (lv_opa_t)v, 0); }
static void nfade_done_hide(lv_anim_t *a){ lv_obj_add_flag((lv_obj_t *)a->var, LV_OBJ_FLAG_HIDDEN); }
static void nfade_done(lv_anim_t *a){ if(g_nhide) lv_obj_add_flag((lv_obj_t *)a->var, LV_OBJ_FLAG_HIDDEN); }   /* faded out: also out of the touch path */
static lv_obj_t *g_nknob;   /* a theme's own dot on the progress ring (the arc's knob is hidden then) */
static void knob_sync(void){
    if(!g_nknob || !g_narc) return;
    const float A = (float)(S(476) + S(6)), wd = (float)S(10), r = A / 2 - wd / 2, th = (270.f + lv_arc_get_value(g_narc) * .36f) * (float)(M_PI / 180.0);
    int pad = lv_obj_get_style_pad_left(g_narc, LV_PART_KNOB); float ks = wd + 2 * pad;   /* the knob's size now: it grows while dragged */
    lv_obj_set_pos(g_nknob, (int)lrintf(S(250) + r * cosf(th) - U2W_RIMKNOB / 2), (int)lrintf(S(250) + r * sinf(th) - U2W_RIMKNOB / 2));
    lv_obj_set_style_transform_pivot_x(g_nknob, U2W_RIMKNOB / 2, 0); lv_obj_set_style_transform_pivot_y(g_nknob, U2W_RIMKNOB / 2, 0); lv_obj_set_style_transform_scale(g_nknob, (int)lrintf(256.f * ks / U2W_RIMKNOB), 0);
}
static void knob_exec(void *o, int32_t v){ lv_obj_set_style_pad_all(o, v, LV_PART_KNOB); knob_sync(); }
static void knob_grow(int on){
    if(!g_narc) return; lv_anim_delete(g_narc, knob_exec);
    lv_anim_t a; lv_anim_init(&a); lv_anim_set_var(&a, g_narc); lv_anim_set_exec_cb(&a, knob_exec);
    lv_anim_set_values(&a, lv_obj_get_style_pad_left(g_narc, LV_PART_KNOB), on ? S(11) : S(4)); lv_anim_set_duration(&a, 180);
    lv_anim_set_path_cb(&a, on ? lv_anim_path_overshoot : lv_anim_path_ease_out); lv_anim_start(&a);
}
static lv_obj_t *g_nskp, *g_nsk;   /* the big "1:23 / -2:10" pill while adjusting */
static void nsk_del(lv_event_t *e){ if(g_nskp == lv_event_get_target(e)) g_nskp = g_nsk = NULL; }
static void nsk_set(int pct){
    if(!D || D->now < 0) return;
    const u2_song *sg = &D->songs[D->now]; int t = sg->dur_s * pct / 100, left = sg->dur_s - t; char b[40];
    if(g_nsk){ snprintf(b, sizeof b, "%d:%02d / -%d:%02d", t / 60, t % 60, left / 60, left % 60); lv_label_set_text(g_nsk, b); }
    if(g_nlA && g_nlB){ char a[12], c[12]; snprintf(a, sizeof a, "%d:%02d", t / 60, t % 60); snprintf(c, sizeof c, "-%d:%02d", left / 60, left % 60); lv_label_set_text(g_nlA, a); lv_label_set_text(g_nlB, c); lv_obj_set_style_text_color(g_nlA, C(tow_(OVM_, .35f)), 0); lv_obj_set_style_text_color(g_nlB, C(OVM_), 0); }
}
/* ---- Now Playing physics ----------------------------------------------------------------------------------------------------
 * The disc and the ring are two small spring systems rather than keyframes. Each has a soft side (inertia, lag, overshoot) and hard limits
 * (the ring never leaves 0..1000, the disc never strays more than 100 deg from where the finger asks, speeds are capped), so they feel alive
 * and cannot run away.
 *   disc : torque = k (finger angle - angle) - c w while a finger is scrubbing; otherwise its speed relaxes to the playing speed (inertia: it spins up
 *          and coasts down), so a scrub that hits the end of the track overshoots and settles back instead of stopping dead
 *   ring : follows the playback position (interpolated between the 1 Hz updates, so it moves continuously) through a critically damped spring,
 *          and the finger through a stiffer, slightly under-damped one; after a release it keeps the finger's value until the player confirms it  */
static float g_th, g_om, g_tht;
static float g_pv, g_pvv, g_scrubv, g_sprev;
int u2dev_pos(long *ms, unsigned *rx);
static uint32_t g_pt_last, g_ptp, g_hold_until; static int g_pbase_s = -1;
static float nphys_play_target(void){
    if(!D || D->now < 0) return 0; const u2_song *s = &D->songs[D->now]; if(s->dur_s <= 0) return 0;
    float ms = D->pos_s * 1000.f; if(D->playing) ms += fminf(999.f, (float)(lv_tick_get() - g_ptp));
    { long pm; unsigned rx; if(u2dev_pos(&pm, &rx)){ ms = (float)pm; if(D->playing){ int32_t el = (int32_t)(lv_tick_get() - rx); if(el < 0) el = 0; if(el > 1500) el = 1500; ms += (float)el; } } }   /* the player's own millisecond position, from the moment it arrived */
    float v = ms / (s->dur_s * 1000.f) * 1000.f; return v < 0 ? 0 : v > 1000 ? 1000 : v;
}
static void nphys_cb(lv_timer_t *t){
    if(!g_narc || !g_nroot){ return; }
    uint32_t now = lv_tick_get();
    if(lv_obj_has_flag(g_nroot, LV_OBJ_FLAG_HIDDEN)){ g_pt_last = now; return; }
    float dt = (now - g_pt_last) / 1000.f; g_pt_last = now; if(dt < .004f) dt = .004f; if(dt > .08f) dt = .08f;
    int scrub = g_sdown;
    float play = nphys_play_target(), tgt;
    if(scrub) tgt = g_scrubv;
    else if(now < g_hold_until){ tgt = g_scrubv; if(fabsf(play - g_scrubv) < 12) g_hold_until = 0; }
    else tgt = play;
    int nsub = (int)ceilf(dt / .012f); float h = dt / nsub;   /* small steps: the stiff ring spring stays stable even after a slow frame */
    for(int s = 0; s < nsub; s++){
        if(scrub){
            float err = g_tht - g_th; if(err > 100) g_th = g_tht - 100; else if(err < -100) g_th = g_tht + 100;   /* hard limit on how far it may lag */
            g_om += (170.f * (g_tht - g_th) - 13.f * g_om) * h;
        } else {
            float wd = D && D->playing ? 360.f / (NREV_MS / 1000.f) : 0;
            g_om += (wd - g_om) * (1.f - expf(-h / .4f));
        }
        if(g_om > 900) g_om = 900; if(g_om < -900) g_om = -900;
        g_th += g_om * h;
        float k = scrub ? 800.f : 70.f, c = 2.f * sqrtf(k) * (scrub ? .85f : 1.f);
        g_pvv += (k * (tgt - g_pv) - c * g_pvv) * h; g_pv += g_pvv * h;
        if(g_pv < 0){ g_pv = 0; if(g_pvv < 0) g_pvv = 0; } if(g_pv > 1000){ g_pv = 1000; if(g_pvv > 0) g_pvv = 0; }   /* the ring itself is hard-limited */
    }
    if(g_th > 720 || g_th < -720){ float w = floorf(g_th / 360.f) * 360.f; g_th -= w; g_tht -= w; }
    int iv = (int)lrintf(g_pv); if(iv != lv_arc_get_value(g_narc)){ lv_arc_set_value(g_narc, iv); knob_sync(); }
    if(g_nart && lv_image_get_src(g_nart) != &g_nodsc && (fabsf(g_om) > .5f || scrub)) nspin_bind();
    int tenths = ((int)lrintf(g_th * 10.f) % 3600 + 3600) % 3600;
    if(tenths != g_nang && lv_image_get_src(g_nart) == &g_nodsc){ g_nang = tenths; nrot_frame(g_nang); }
    if(!scrub && !(D && D->playing) && fabsf(g_om) < .2f && fabsf(g_pvv) < .3f && fabsf(tgt - g_pv) < .5f && now >= g_hold_until){ g_nspin = NULL; lv_timer_delete(t); }   /* settled: stop ticking */
}
static void nphys_reset(void){ g_om = 0; g_th = fmodf(g_th, 360.f); g_tht = g_th; g_nang = ((int)lrintf(g_th * 10.f) % 3600 + 3600) % 3600;   /* the disc keeps its angle across a rebuild (sleep / wake, leaving and coming back) */ g_pv = nphys_play_target(); g_pvv = 0; g_hold_until = 0; }
static void nspin_update(void){
    if(!g_narc || !D || D->now < 0) return;
    if(!g_nspin){ g_pt_last = lv_tick_get(); g_nspin = lv_timer_create(nphys_cb, 33, NULL); }
}
static void seek_apply(int pct){   /* the ring dragged: the two times follow the finger at once; the dot and the disc follow it through the springs */
    g_seek_pct = pct; g_scrubv = pct * 10.f; nsk_set(pct);
    g_tht += (pct - g_sprev) * 3.6f; g_sprev = (float)pct; nspin_update();
}
static uint32_t g_spt;
static int g_ngdone;   /* this touch already did its one thing as a swipe: its release must not also be a tap */
static int g_spend; static int g_spx, g_spy;   /* a press on the ring that has not yet shown whether it is a scrub or an edge swipe */
static void nsk_show(void){
    if(!g_nroot || !g_nhide) return; if(g_nskp) lv_obj_delete(g_nskp);
    g_nskp = R_(g_nroot, 95, 215, 310, 70, 35, 0x000000, 190); lv_obj_remove_flag(g_nskp, LV_OBJ_FLAG_CLICKABLE);
    g_nsk = T_(g_nskp, "0:00", 30, 700, 0xffffff, LV_OPA_COVER, 0, 18, 310, 36, LV_TEXT_ALIGN_CENTER);
    lv_obj_add_event_cb(g_nskp, nsk_del, LV_EVENT_DELETE, NULL); nsk_set((int)g_hpos);
    lv_anim_delete(g_nskp, nfade_exec); lv_obj_set_style_opa(g_nskp, 0, 0);
    lv_anim_t a; lv_anim_init(&a); lv_anim_set_var(&a, g_nskp); lv_anim_set_exec_cb(&a, nfade_exec); lv_anim_set_values(&a, 0, 255); lv_anim_set_duration(&a, 160); lv_anim_start(&a);
}
static void nsk_gone(lv_anim_t *a){ if(g_nskp == a->var) lv_obj_delete_async(g_nskp); }
static void nsk_hide(void){
    if(!g_nskp) return; lv_anim_delete(g_nskp, nfade_exec);
    lv_anim_t a; lv_anim_init(&a); lv_anim_set_var(&a, g_nskp); lv_anim_set_exec_cb(&a, nfade_exec); lv_anim_set_values(&a, 255, 0);
    lv_anim_set_delay(&a, 700); lv_anim_set_duration(&a, 260); lv_anim_set_completed_cb(&a, nsk_gone); lv_anim_start(&a);
}
static int g_lscr, g_lsy;   /* a finger is scrolling the art-mode lyrics: 0/1, last y */
static int lyr_scroll_ok(void); static void lyr_scroll_drag(int dy); static void lyr_scroll_end(void);
static lv_obj_t *g_ndot;
static void dotcatch_hit(lv_event_t *e){
    lv_hit_test_info_t *hi = (lv_hit_test_info_t *)lv_event_get_param(e); if(!hi || !g_narc) { if(hi) hi->res = false; return; }
    const float A = (float)(S(476) + S(6)), wd = (float)S(10), r = A / 2 - wd / 2, th = (270.f + lv_arc_get_value(g_narc) * .36f) * (float)(M_PI / 180.0);
    float dx = hi->point->x - (S(250) + r * cosf(th)), dy = hi->point->y - (S(250) + r * sinf(th));
    hi->res = dx * dx + dy * dy <= 30.f * 30.f;   /* only a thumb-sized patch around the dot; everything else falls through to what is underneath */
}
static void now_arc_cb(lv_event_t *e){
    lv_event_code_t c = lv_event_get_code(e); lv_indev_t *in = lv_indev_active(); if(!in) return;
    if(c == LV_EVENT_PRESSED || c == LV_EVENT_PRESSING) g_gest_t = lv_tick_get();
    lv_point_t p; lv_indev_get_point(in, &p);
    if(c == LV_EVENT_PRESSED){
        g_ngy0 = p.y; g_ngx0 = p.x; g_hold = 0; g_hsup = 0; g_ngdone = 0; g_lscr = 0;
        float dx = p.x - 180.f, dy = p.y - 180.f; g_seeking = (dx * dx + dy * dy >= 158.f * 158.f);
        g_spend = g_seeking; g_spx = p.x; g_spy = p.y; g_spt = lv_tick_get();   /* nothing moves until the finger shows it is scrubbing along the ring */
    } else if(c == LV_EVENT_PRESSING && !g_seeking && !g_hold && (g_lscr || lyr_scroll_ok())){   /* art mode with lyrics: an up/down drag scrolls them (and is not a swipe or a tap) */
        if(!g_lscr){ int dx = p.x - g_ngx0, dy = p.y - g_ngy0; if(abs(dy) > 10 && abs(dy) > abs(dx) * 1.2f && mouse_claim(M_NOWSEEK, g_nseek)){ g_lscr = 1; g_hsup = 1; g_lsy = g_ngy0; } }
        if(g_lscr){ lyr_scroll_drag(p.y - g_lsy); g_lsy = p.y; }
    } else if((c == LV_EVENT_RELEASED || c == LV_EVENT_PRESS_LOST) && g_lscr){
        g_lscr = 0; mouse_release(M_NOWSEEK, g_nseek); lyr_scroll_end();
    } else if(c == LV_EVENT_LONG_PRESSED && !g_seeking && !g_hold && g_narc && D && D->now >= 0 && g_ngy0 >= 40 && abs(p.x - g_ngx0) < 14 && abs(p.y - g_ngy0) < 14 && mouse_claim(M_NOWSEEK, g_nseek)){   /* a finger that is sliding away (a swipe out of Now Playing held a moment too long) is not a hold */   /* hold anywhere: adjust, like the prototype (rotate the finger, 360 deg = the whole song) */
        g_hold = 1; g_sdown = 1; g_hang = atan2f(p.y - 180.f, p.x - 180.f); g_hpos = g_pv / 10.f; g_seek_pct = (int)g_hpos; g_scrubv = g_pv; g_tht = g_th; g_sprev = g_hpos; nspin_update();
        nsk_show(); knob_grow(1);
    } else if(c == LV_EVENT_PRESSING && g_hold){
        float a = atan2f(p.y - 180.f, p.x - 180.f), da = a - g_hang; if(da > 3.14159265f) da -= 6.2831853f; if(da < -3.14159265f) da += 6.2831853f;
        g_hang = a; float dd = da * 57.2957795f;
        g_hpos += dd / 3.6f; if(g_hpos < 0) g_hpos = 0; if(g_hpos > 99.5f) g_hpos = 99.5f;
        g_tht += (g_hpos - g_sprev) * 3.6f; g_sprev = g_hpos;   /* the disc is asked to turn by exactly what the ring moved: past the end it is not, so it overshoots and springs back */
        int v = (int)lrintf(g_hpos); g_seek_pct = v; g_scrubv = g_hpos * 10.f;
        nsk_set(v);
    } else if((c == LV_EVENT_RELEASED || c == LV_EVENT_PRESS_LOST) && g_hold){
        if(c == LV_EVENT_RELEASED && A && A->seek_pct){ A->seek_pct(g_seek_pct); g_hold_until = lv_tick_get() + 1500; }
        mouse_release(M_NOWSEEK, g_nseek); g_hold = 0; g_hsup = 1; g_sdown = 0; nsk_hide(); knob_grow(0);
    } else if(c == LV_EVENT_PRESSING && g_seeking){
        if(g_spend){
            float dx = p.x - g_spx, dy = p.y - g_spy; if(dx * dx + dy * dy < 49.f) return;   /* under ~7 px: still undecided */
            float rx = g_spx - 180.f, ry = g_spy - 180.f, rl = sqrtf(rx * rx + ry * ry); rx /= rl; ry /= rl;
            float rad = dx * rx + dy * ry, tx = dx - rad * rx, ty = dy - rad * ry;
            if(fabsf(rad) > sqrtf(tx * tx + ty * ty)){ g_seeking = 0; g_spend = 0; return; }   /* across the ring, not along it: a swipe (back / menu), not a scrub */
            if(!mouse_claim(M_NOWSEEK, g_nseek)){ g_seeking = 0; g_spend = 0; return; }
            g_spend = 0; g_sdown = 1; knob_grow(1); g_scrubv = g_pv; g_tht = g_th; g_sprev = g_pv / 10.f; g_rpr = -1; seek_apply(ring_drag_pct((lv_point_t){ g_spx, g_spy }));
        }
        seek_apply(ring_drag_pct(p));
    } else if((c == LV_EVENT_RELEASED || c == LV_EVENT_PRESS_LOST) && g_seeking){
        mouse_release(M_NOWSEEK, g_nseek);
        if(g_spend){ g_spend = 0; if(c == LV_EVENT_RELEASED && !g_nhide && A && A->seek_pct && lv_tick_elaps(g_spt) < 350){ g_sprev = g_pv / 10.f; seek_apply(ring_pct((lv_point_t){ g_spx, g_spy })); g_pv = g_scrubv; g_pvv = 0; if(g_narc) lv_arc_set_value(g_narc, (int)lrintf(g_pv)); A->seek_pct(g_seek_pct); g_hold_until = lv_tick_get() + 1500; } g_sdown = 0; }   /* a still tap on the ring seeks there, but not in art mode: the ring is hidden, so it is not a button (a drag or a hold still scrubs, with the time pill) */
        else { if(c == LV_EVENT_RELEASED && A && A->seek_pct){ A->seek_pct(g_seek_pct); g_hold_until = lv_tick_get() + 1500; } g_sdown = 0; knob_grow(0); }
        g_seek_rel = lv_tick_get(); g_seeking = 0;   /* the scrub is over: the island can be pulled up again at once (the tap that follows is told apart by the time stamp) */
    } else if(c == LV_EVENT_CLICKED && !g_seeking && lv_tick_elaps(g_seek_rel) > 120 && !g_hsup && g_nroot && !g_ngdone && (p.x - g_ngx0) * (p.x - g_ngx0) + (p.y - g_ngy0) * (p.y - g_ngy0) <= 12 * 12){   /* a finger that already swiped (skip / back) or moved is not a tap on the art */
        fprintf(stderr, "u2np art-click hide->%d dx=%d dy=%d\n", !g_nhide, p.x - g_ngx0, p.y - g_ngy0); fflush(stderr);   /* a tap on the artwork: hide the controls to see the cover, tap again to bring them back */
        g_nhide = !g_nhide;
        for(uint32_t i = 0; i < lv_obj_get_child_count(g_nroot); i++){
            lv_obj_t *ch = lv_obj_get_child(g_nroot, i); if(ch == g_nart || ch == g_nseek || ch == g_nbig || ch == g_ndot) continue;   /* the progress ring goes too: art-only means art only */
            lv_anim_delete(ch, nfade_exec);
            lv_anim_t an; lv_anim_init(&an); lv_anim_set_var(&an, ch); lv_anim_set_exec_cb(&an, nfade_exec);
            lv_anim_set_duration(&an, 280); lv_anim_set_path_cb(&an, lv_anim_path_ease_in_out);
            int cur = lv_obj_get_style_opa(ch, 0);
            if(g_nhide){ lv_anim_set_values(&an, cur, 0); lv_anim_set_completed_cb(&an, nfade_done); }
            else { lv_obj_remove_flag(ch, LV_OBJ_FLAG_HIDDEN); lv_anim_set_values(&an, cur, 255); }
            lv_anim_start(&an);
        }
        if(g_nbig && lv_obj_is_valid(g_nbig) && lyr_on()){   /* with lyrics showing, the bare cover carries them at a larger size */
            lv_anim_delete(g_nbig, nfade_grp_exec); lv_obj_remove_flag(g_nbig, LV_OBJ_FLAG_HIDDEN);
            lv_anim_t bn; lv_anim_init(&bn); lv_anim_set_var(&bn, g_nbig); lv_anim_set_exec_cb(&bn, nfade_grp_exec); lv_anim_set_duration(&bn, 280); lv_anim_set_path_cb(&bn, lv_anim_path_ease_in_out);
            int bc = lv_obj_get_style_opa_layered(g_nbig, 0); lv_anim_set_values(&bn, bc, g_nhide ? 255 : 0); if(!g_nhide) lv_anim_set_completed_cb(&bn, nfade_done_hide); lv_anim_start(&bn);
        }
    }
}
static void now_gesture_cb(lv_event_t *e){
    (void)e; lv_indev_t *in = lv_indev_active(); if(!in || g_seeking || g_hold || g_hsup) return;
    if(g_ngy0 < 40) return;   /* a pull from the top island opens the quick-settings shade (main loop), not Back */
    if(g_ngx0 < 70) return;   /* a swipe in from the left edge is Back / Menu, never 'previous song' */
    lv_dir_t d = lv_indev_get_gesture_dir(in);
    if(d == LV_DIR_BOTTOM || d == LV_DIR_LEFT || d == LV_DIR_RIGHT) g_ngdone = 1;
    if(d == LV_DIR_BOTTOM && A && A->back) A->back();
    else if(d == LV_DIR_LEFT && A && A->next) A->next();      /* swipe on the artwork: next / previous track */
    else if(d == LV_DIR_RIGHT && A && A->prev) A->prev();
}
static void queue_fill_fwd(lv_obj_t *r);
/* the queue rising under a pull: a clip window that widens from 60% to 100% (the prototype scales the whole sheet; a scaled layer is too big for the device's draw budget, so the content keeps its size and the window opens around it) */
static lv_obj_t *qwin_create(lv_obj_t *parent){
    lv_obj_t *w = lv_obj_create(parent); lv_obj_remove_style_all(w); lv_obj_set_size(w, 360, 360); lv_obj_set_pos(w, 0, 360);
    lv_obj_clear_flag(w, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t *in = lv_obj_create(w); lv_obj_remove_style_all(in); lv_obj_set_size(in, 360, 360); lv_obj_set_pos(in, 0, 0);
    lv_obj_clear_flag(in, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    queue_fill_fwd(in);
    return w;
}
static void pq_geom(lv_obj_t *win, int h){
    if(!win) return;
    float k = h / 0.72f / 380.f; if(k > 1) k = 1; if(k < 0) k = 0;
    float sm = k * k * (3.f - 2.f * k);   /* eased: the sheet widens gently, not in a straight line from a narrow start */
    (void)sm; int W = 360, x = 0;   /* full width from the first pixel: no side gaps while it is pulled */
    lv_obj_set_pos(win, x, 360 - h); lv_obj_set_size(win, W, 360);
    lv_obj_t *in = lv_obj_get_child(win, 0); if(in) lv_obj_set_pos(in, -x, 0);
}
static lv_obj_t *g_nartl;   /* the artist name on the Now Playing sheet: it pops when tapped */
static lv_obj_t *g_nbox, *g_qov; static int g_nsy, g_nsx, g_ndy, g_nmv, g_npull; static uint32_t g_npt;
static void nbox_del(lv_event_t *e){ if(g_nbox == lv_event_get_target(e)) g_nbox = NULL; }
static void qov_del(lv_event_t *e){ if(g_qov == lv_event_get_target(e)) g_qov = NULL; }
static void pull_apply(int h){   if(!g_nbox) return;   /* h: finger travel in px (0 .. 360): the queue rises under the finger, the song sheet rides up and fades */
    if(h < 0) h = 0; if(h > 360) h = 360;
    g_ndy = -h;
    pq_geom(g_qov, h);
    lv_obj_set_style_translate_y(g_nbox, -h, 0);
    float hc = h / 0.72f; int op = (int)(255 * fmaxf(0, 1 - hc / 200.f));
    lv_obj_set_style_opa(g_nbox, op, 0);
}
static void pull_cleanup(void){
    if(g_qov){ lv_obj_delete(g_qov); g_qov = NULL; }
    if(g_nbox){ lv_obj_set_style_translate_y(g_nbox, 0, 0); lv_obj_set_style_opa(g_nbox, LV_OPA_COVER, 0); }
    g_npull = 0; g_ndy = 0;
}
void u2_now_pull_cancel(void){ if(g_nbox || g_qov) pull_cleanup(); }
static void pull_exec(void *o, int32_t v){ (void)o; pull_apply(v); }
static void pull_done_commit(lv_anim_t *a){ (void)a; pull_cleanup(); g_u2_queue_instant = 1; if(A && A->queue) A->queue(); }
static void pull_done_cancel(lv_anim_t *a){ (void)a; pull_cleanup(); }
/* ---- the Now Playing info island, as one modular system -------------------------------------------------------------------------------------------------
 * Everything the island does is two numbers, each a spring: k (how far the old text has been wiped off to the left, 0..1) and w (how wide and dark the island is, 0 = the
 * title island, 1 = the lyrics island). A finger pins a spring to itself 1:1; letting go sets its target and keeps the finger's speed, so a flick carries and a slow
 * release settles gently. One timer steps the springs and one function (ils_apply) turns k and w into geometry: nothing else moves the island. */
static int g_isl_lyr;
typedef struct { float x, v, t, k, c; uint32_t pt; int pin; } spr_t;
static spr_t g_isl_k = { 0, 0, 0, 380.f, 36.f, 0, 0 }, g_isl_w = { 0, 0, 0, 300.f, 22.f, 0, 0 };
#define ISL_X0 122     /* the title island, css */
#define ISL_X1 378
#define ISL_WX0 70     /* the lyrics island */
#define ISL_WX1 430
#define ISL_TRAVEL 276 /* css a finger travels for the whole wipe: the island's width and a little */
#define ISL_COMMIT 0.14f   /* the speed dial's rule: a drag past a seventh of the way commits */
#define LYR_ON (g_isl_lyr)
static int lyr_on(void){ return LYR_ON; }
static lv_obj_t *g_ninfo, *g_nsq, *g_nsh, *g_nlyc, *g_nclip; static int g_lyr_drag; static lv_timer_t *g_isl_tm; static uint32_t g_isl_t;
static lv_point_precise_t g_sqp[28];
static void spr_pin(spr_t *s, float val){   /* the finger holds the spring; its speed is remembered for the release */
    uint32_t now = lv_tick_get(); float dt = (now - s->pt) / 1000.f;
    if(s->pin && dt > 0.001f) s->v = 0.6f * s->v + 0.4f * (val - s->x) / dt;
    s->x = val; s->pt = now; s->pin = 1;
}
static void spr_step(spr_t *s, float dt){ float a = s->k * (s->t - s->x) - s->c * s->v; s->v += a * dt; s->x += s->v * dt; }
static int spr_rest(const spr_t *s){ return !s->pin && fabsf(s->t - s->x) < .002f && fabsf(s->v) < .03f; }
static void lyr_list_tick_pub(void);
static void ils_apply(void){
    float k = g_isl_k.x, w = g_isl_w.x; float kc = k < 0 ? 0 : k > 1 ? 1 : k, wc = w < 0 ? 0 : w > 1 ? 1 : w;
    if(g_ninfo && lv_obj_is_valid(g_ninfo)) lv_obj_set_style_translate_x(g_ninfo, -(int)((S(ISL_TRAVEL)) * kc), 0);
    if(g_nclip && lv_obj_is_valid(g_nclip)){ if(kc >= .999f) lv_obj_add_flag(g_nclip, LV_OBJ_FLAG_HIDDEN); else lv_obj_remove_flag(g_nclip, LV_OBJ_FLAG_HIDDEN); }
    if(g_nsq && lv_obj_is_valid(g_nsq)){ float f = 1 - wc * 2.2f; if(f < 0) f = 0; lv_obj_set_style_translate_x(g_nsq, (int)(S(ISL_TRAVEL) * (1 - kc)), 0); if(f <= 0) lv_obj_add_flag(g_nsq, LV_OBJ_FLAG_HIDDEN); }
    if(g_nsh && lv_obj_is_valid(g_nsh)){
        int x0 = S(ISL_X0) + (int)((S(ISL_WX0) - S(ISL_X0)) * w), x1 = S(ISL_X1) + (int)((S(ISL_WX1) - S(ISL_X1)) * w); if(x0 < S(8)) x0 = S(8); if(x1 > S(492)) x1 = S(492);
        lv_obj_set_x(g_nsh, x0); lv_obj_set_width(g_nsh, x1 - x0);
        uint32_t b0 = OVC_; int m = (int)(wc * 215); uint32_t rr = (b0 >> 16 & 255) * (255 - m) / 255, gg = (b0 >> 8 & 255) * (255 - m) / 255, bb = (b0 & 255) * (255 - m) / 255;
        lv_obj_set_style_bg_color(g_nsh, C((rr << 16) | (gg << 8) | bb), 0); lv_obj_set_style_bg_opa(g_nsh, (lv_opa_t)(OVA_ + (252 - OVA_) * wc), 0);
    }
    if(g_nlyc && lv_obj_is_valid(g_nlyc)){ float f = (wc - .2f) / .6f; if(f < 0) f = 0; if(f > 1) f = 1; lv_obj_set_style_opa(g_nlyc, (lv_opa_t)(255 * f), 0); if(f <= 0) lv_obj_add_flag(g_nlyc, LV_OBJ_FLAG_HIDDEN); else lv_obj_remove_flag(g_nlyc, LV_OBJ_FLAG_HIDDEN); }
}
/* the island has ONE master switch, g_isl_lyr (lyrics island on / off); the springs only decide how it gets there. They run inside an lv_anim that always ends, and its end
 * snaps both springs onto the switch, so the island can never be left half-way: whatever else happens, ils_settle() puts it on one side. */
static void ils_snap(void){
    g_isl_k.pin = g_isl_w.pin = 0; g_isl_k.x = g_isl_k.t = g_isl_w.x = g_isl_w.t = g_isl_lyr ? 1.f : 0.f; g_isl_k.v = g_isl_w.v = 0;
    ils_apply(); if(g_nsq && lv_obj_is_valid(g_nsq)) lv_obj_delete(g_nsq); g_nsq = NULL;
}
static void ils_exec(void *var, int32_t v){
    (void)var; (void)v; uint32_t now = lv_tick_get(); float dt = (now - g_isl_t) / 1000.f; g_isl_t = now; if(dt > .05f) dt = .05f; if(dt <= 0) return;
    int n = (int)ceilf(dt / .004f); if(n < 1) n = 1; float h = dt / n;
    for(int i = 0; i < n; i++){ if(!g_isl_k.pin) spr_step(&g_isl_k, h); if(!g_isl_w.pin) spr_step(&g_isl_w, h); }
    ils_apply();
}
static void ils_done(lv_anim_t *a){ (void)a; if(!g_lyr_drag) ils_snap(); }
static void ils_run(void){   /* (re)start the stepping: one second is plenty for the springs, and the end of it settles them for good */
    g_isl_t = lv_tick_get(); lv_anim_delete(&g_isl_k, ils_exec);
    lv_anim_t an; lv_anim_init(&an); lv_anim_set_var(&an, &g_isl_k); lv_anim_set_exec_cb(&an, ils_exec); lv_anim_set_values(&an, 0, 1000); lv_anim_set_duration(&an, 1000);
    lv_anim_set_path_cb(&an, lv_anim_path_linear); lv_anim_set_completed_cb(&an, ils_done); lv_anim_start(&an);
}
static void ils_settle(void){   /* called every tick of the lyrics service: an island that is neither held, nor being moved, nor on its switch's side goes there now */
    if(g_lyr_drag || g_isl_k.pin || g_isl_w.pin || lv_anim_get(&g_isl_k, ils_exec)) return;
    float t = g_isl_lyr ? 1.f : 0.f; if(fabsf(g_isl_k.x - t) > .002f || fabsf(g_isl_w.x - t) > .002f || g_nsq) ils_snap();
}
static void ils_to(int lyrics){   /* flip the switch, then aim both springs at it; widening is a little springy, narrowing is critically damped (no bounce) */
    if(lyrics) u2_hint_mark(H_NPISL);
    g_isl_lyr = lyrics; g_isl_k.pin = g_isl_w.pin = 0; g_isl_k.t = g_isl_w.t = lyrics ? 1.f : 0.f;
    g_isl_k.k = 380.f; g_isl_k.c = 38.f; g_isl_w.k = lyrics ? 300.f : 420.f; g_isl_w.c = lyrics ? 22.f : 41.f;
    ils_run();
}
/* ---- first-run hints ----------------------------------------------------------------------------------------------------------------------
 * Things that are not obvious (a swipe, a tap target) show themselves once: the element nudges the way it can be moved and springs back, up to three times (1.3 s between any two
 * hints), and stops the instant a finger lands. Each hint has one flag; doing the real action (or Settings > Hints off) marks it done, and Settings > Hints on makes every one new again.
 * The flags live in /usr/data/ui2_hints ("<done bitmask> <hints on>"); a missing file = a fresh flash: all hints pending. */
#define HINTS_FILE "/usr/data/ui2_hints"
static unsigned g_hmask; static int g_hon = 1, g_hload;
static void hints_load(void){ if(g_hload) return; g_hload = 1; FILE *f = fopen(HINTS_FILE, "r"); if(f){ unsigned m = 0; int on = 1; if(fscanf(f, "%u %d", &m, &on) == 2){ g_hmask = m; g_hon = on; } fclose(f); } }
static void hints_save(void){ FILE *f = fopen(HINTS_FILE, "w"); if(f){ fprintf(f, "%u %d\n", g_hmask, g_hon); fflush(f); fsync(fileno(f)); fclose(f); } }
typedef struct { int h, kind, a, b; lv_obj_t *obj; int under; } hint_t;
static hint_t g_hp = { -1, 0, 0, 0, NULL, 0 };
static lv_obj_t *g_ha_obj[H_N]; static int g_ha_kind[H_N], g_ha_a[H_N], g_hplays[H_N]; static uint32_t g_ha_t0[H_N], g_h_gap; static lv_timer_t *g_h_tm;
static void hint_stop(void);
int u2_hints_on(void){ hints_load(); return g_hon; }
static int hint_done(int h){ hints_load(); return !g_hon || ((g_hmask >> h) & 1u); }
static int hint_done_x(int h){ return h == H_SONGQ ? (hint_done(H_SONGQ) && hint_done(H_SONGA)) : hint_done(h); }   /* the song swipe hint has two halves: right (play next) and left (add to queue) */
void u2_hints_set(int on){ hints_load(); g_hon = on ? 1 : 0; g_hmask = on ? 0u : ((1u << H_N) - 1u); for(int i = 0; i < H_N; i++) g_hplays[i] = 0; hints_save(); hint_stop(); }
void u2_hint_mark(int h){ hints_load(); if(h < 0 || h >= H_N || ((g_hmask >> h) & 1u)) return; g_hmask |= 1u << h; if(g_hmask == (1u << H_N) - 1u) g_hon = 0;   /* every hint shown and used: the switch turns itself off */
    hints_save(); if(g_hp.h == h) hint_stop(); }
static float hint_shape(int kind, int32_t t){   /* 0 .. 1 .. 0 over t = 0..1000 */
    if(kind == HK_SCALE){ if(t < 400){ float u = t / 400.f, q = 1 - u; return 1 - q * q * q; } float u = (t - 400) / 600.f; if(u > 1) u = 1; return 1 - u * u * (3 - 2 * u); }   /* a quick swell, then back */
    if(t < 620){ float u = t / 620.f, q = 1 - u; return 1 - q * q * q * q; }   /* eases out and slows to a stop at the far end, like a string at its limit ... */
    float u = (t - 620) / 380.f; if(u > 1) u = 1; return 1 - u * u * (3 - 2 * u);   /* ... then springs back */
}
static int hint_pressed(void){ lv_indev_t *in = lv_indev_get_next(NULL); return in && lv_indev_get_state(in) == LV_INDEV_STATE_PRESSED; }
static void hint_row_x(int x){
    lv_obj_t *row = g_hp.obj; lv_obj_set_style_translate_x(row, x, 0);
    if(!g_sw.ga || !g_sw.gz) return;
    if(x > 0){ lv_obj_remove_flag(g_sw.ga, LV_OBJ_FLAG_HIDDEN); lv_obj_add_flag(g_sw.gz, LV_OBJ_FLAG_HIDDEN); } else { lv_obj_add_flag(g_sw.ga, LV_OBJ_FLAG_HIDDEN); lv_obj_remove_flag(g_sw.gz, LV_OBJ_FLAG_HIDDEN); }
    lv_obj_set_style_bg_color(g_sw.ga, C(0x2a4d29), 0); lv_obj_set_style_image_recolor(g_sw.gai, C(0xb9dcb7), 0);
    lv_obj_set_style_bg_color(g_sw.gz, C(0x5a2c2c), 0); lv_obj_set_style_image_recolor(g_sw.gzi, C(0xe9bcbc), 0);
}
static void hint_exec(void *var, int32_t t){
    (void)var; if(g_hp.h < 0) return;
    if(!g_hp.obj || !lv_obj_is_valid(g_hp.obj) || hint_pressed()){ hint_stop(); return; }   /* a finger on the screen, or the screen gone: the script is dropped at once */
    float f = hint_shape(g_hp.kind, t);
    switch(g_hp.kind){
    case HK_ROW: hint_row_x((int)lrintf(g_hp.a * f)); break;
    case HK_Y: lv_obj_set_style_translate_y(g_hp.obj, (int)lrintf(g_hp.a * f), 0); if(g_nclip && lv_obj_is_valid(g_nclip)) lv_obj_set_style_translate_y(g_nclip, (int)lrintf(g_hp.a * f), 0); break;
    case HK_SCALE: lv_obj_set_style_transform_scale(g_hp.obj, 256 + (int)lrintf(g_hp.a * f), 0); break;
    case HK_SCROLLX: g_dpin = 1; lv_obj_scroll_to_x(g_hp.obj, g_hp.b + (int)lrintf(g_hp.a * f), LV_ANIM_OFF); g_dpin = 0; break;
    case HK_LOCK: u2_lock_hint_drag(-(int)lrintf(g_hp.a * f)); break;
    case HK_ISL: { float pr = .22f * f; spr_pin(&g_isl_k, pr); ils_apply(); } break;
    }
}
static void hint_restore(void){
    lv_obj_t *o = g_hp.obj; int ok = o && lv_obj_is_valid(o);
    switch(g_hp.kind){
    case HK_ROW: if(g_hp.under && g_sw.row == o && g_sw.on){ lv_obj_set_style_translate_x(o, 0, 0); sw_release_row(0); g_sw.row = NULL; } else if(ok) lv_obj_set_style_translate_x(o, 0, 0); break;
    case HK_Y: if(ok) lv_obj_set_style_translate_y(o, 0, 0); if(g_nclip && lv_obj_is_valid(g_nclip)) lv_obj_set_style_translate_y(g_nclip, 0, 0); break;
    case HK_SCALE: if(ok) lv_obj_set_style_transform_scale(o, 256, 0); break;
    case HK_SCROLLX: if(ok){ g_dpin = 1; lv_obj_scroll_to_x(o, g_hp.b, LV_ANIM_OFF); g_dpin = 0; } break;
    case HK_LOCK: u2_lock_hint_drag(0); break;
    case HK_ISL: g_lyr_drag = 0; ils_to(g_isl_lyr); break;   /* the island's own spring takes it home */
    }
}
static void hint_stop(void){
    if(g_hp.h < 0) return;
    lv_anim_delete(&g_hp, hint_exec); hint_restore(); g_hp.h = -1; g_hp.obj = NULL; g_h_gap = lv_tick_get() + 1300;
}
static void hint_completed(lv_anim_t *a){ (void)a; hint_stop(); }
static lv_obj_t *hint_songrow(void){   /* the row nearest the middle of the Songs list */
    if(!g_ssc || !lv_obj_is_valid(g_ssc)) return NULL;
    int sy = (int)lv_obj_get_scroll_y(g_ssc), vh = lv_obj_get_height(g_ssc), best = 1 << 30; lv_obj_t *r = NULL;
    for(int k = 0; k < g_sn && k < SL_MAX; k++){ lv_obj_t *o = g_srow[k]; if(!o || !lv_obj_is_valid(o)) continue; int cy = lv_obj_get_y(o) + lv_obj_get_height(o) / 2 - sy, d = abs(cy - vh / 2);
        if(cy > lv_obj_get_height(o) / 2 && cy < vh - lv_obj_get_height(o) / 2 && d < best){ best = d; r = o; } }
    return r;
}
static void hint_begin(int h){
    lv_obj_t *o = g_ha_obj[h]; int kind = g_ha_kind[h];
    g_hp.h = h; g_hp.kind = kind; g_hp.a = g_ha_a[h]; g_hp.b = 0; g_hp.obj = o; g_hp.under = 0; int dur = 1000;
    if(h == H_SONGQ){ int rok = !hint_done(H_SONGQ), lok = !hint_done(H_SONGA); int left = rok && lok ? (g_hplays[h] & 1) : lok; g_hp.a = left ? -abs(g_ha_a[h]) : abs(g_ha_a[h]); }   /* the four tries alternate: right, left, right, left */
    if(kind == HK_ROW){
        lv_obj_t *row = h == H_SONGQ ? hint_songrow() : o; if(!row || g_sw.on || g_sw.row){ g_hp.h = -1; g_hp.obj = NULL; return; }
        g_sw.row = row; g_sw.kind = h == H_MINI ? SW_MINI : SW_SONG; sw_open(row, g_sw.kind); g_hp.obj = row; g_hp.under = 1;
    } else if(kind == HK_SCALE){ lv_obj_update_layout(o); lv_obj_set_style_transform_pivot_x(o, lv_obj_get_width(o) / 2, 0); lv_obj_set_style_transform_pivot_y(o, lv_obj_get_height(o) / 2, 0); dur = 800; }
    else if(kind == HK_SCROLLX) g_hp.b = (int)lv_obj_get_scroll_x(o);
    else if(kind == HK_ISL){ g_isl_k.pin = g_isl_w.pin = 0; g_isl_k.pt = g_isl_w.pt = lv_tick_get(); g_lyr_drag = 1; ils_run(); }
    g_hplays[h]++; fprintf(stderr, "u2hint begin h=%d kind=%d plays=%d\n", h, kind, g_hplays[h]);
    lv_anim_t an; lv_anim_init(&an); lv_anim_set_var(&an, &g_hp); lv_anim_set_exec_cb(&an, hint_exec); lv_anim_set_values(&an, 0, 1000); lv_anim_set_duration(&an, dur);
    lv_anim_set_path_cb(&an, lv_anim_path_linear); lv_anim_set_completed_cb(&an, hint_completed); lv_anim_start(&an);
}
static void hint_poll(lv_timer_t *t){
    (void)t; if(g_hp.h >= 0 || lv_tick_get() < g_h_gap || u2_saver() || !u2_hints_on() || hint_pressed()) return;
    int pick = -1;
    for(int h = 0; h < H_N; h++){
        lv_obj_t *o = g_ha_obj[h]; if(!o) continue;
        if(!lv_obj_is_valid(o)){ g_ha_obj[h] = NULL; continue; }
        if(hint_done_x(h) || g_hplays[h] >= (h == H_SONGQ ? 4 : 3) || lv_tick_elaps(g_ha_t0[h]) < 1100 || !lv_obj_is_visible(o)) continue;
        if(h == H_SONGQ && (lv_tick_elaps(g_ssc_move) < 900 || lv_anim_get(&g_thr, thr_exec) || g_rg.on)) continue;   /* only while the list is still */
        if(h == H_DIAL && (lv_obj_get_scroll_x(o) != 0 || lv_obj_get_scroll_right(o) <= 0)) continue;
        if((h == H_NPISL || h == H_UP) && (g_npull || g_lyr_drag || g_seeking || lv_obj_get_style_opa_layered(o, 0) < 200 || (h == H_NPISL && LYR_ON))) continue;
        if(pick < 0 || g_hplays[h] < g_hplays[pick]) pick = h;   /* the hint tried least goes next, so they take turns */
    }
    if(pick >= 0) hint_begin(pick);
}
static void hint_obj_gone(lv_event_t *e){ int h = (int)(intptr_t)lv_event_get_user_data(e); if(h >= 0 && h < H_N && g_ha_obj[h] == lv_event_get_target_obj(e)){ g_ha_obj[h] = NULL; if(g_hp.h == h && g_hp.obj == lv_event_get_target_obj(e)){ lv_anim_delete(&g_hp, hint_exec); g_hp.h = -1; g_hp.obj = NULL; g_h_gap = lv_tick_get() + 1300; } } }
static void hint_arm(int h, lv_obj_t *o, int kind, int a){
    if(!o || h < 0 || h >= H_N) return; hints_load(); if(hint_done_x(h)) return;
    g_hplays[h] = 0; g_ha_obj[h] = o; g_ha_kind[h] = kind; g_ha_a[h] = a; g_ha_t0[h] = lv_tick_get(); lv_obj_add_event_cb(o, hint_obj_gone, LV_EVENT_DELETE, (void *)(intptr_t)h);
    if(!g_h_tm) g_h_tm = lv_timer_create(hint_poll, 200, NULL);
}
static void lyr_squiggle_make(void){
    if(!g_nbox || g_nsq || !g_nclip) return;
    const float W = S(110), A = S(8);   /* two humps, thick */
    for(int i = 0; i < 28; i++){ g_sqp[i].x = (lv_value_precise_t)(i * W / 27); g_sqp[i].y = (lv_value_precise_t)(A + A * sinf(i * (4.f * 3.14159265f / 27.f))); }
    g_nsq = lv_line_create(g_nclip); lv_line_set_points(g_nsq, g_sqp, 28);
    lv_obj_set_style_opa_layered(g_nsq, 250, 0);   /* one picture, blended once: no overlapping dots at the joints while it fades */
    lv_obj_set_style_line_width(g_nsq, S(6), 0); lv_obj_set_style_line_color(g_nsq, C(K_LIGHT), 0); lv_obj_set_style_line_rounded(g_nsq, true, 0);
    lv_obj_set_pos(g_nsq, S(128) - (int)(W / 2), S(68) - (int)A); lv_obj_remove_flag(g_nsq, LV_OBJ_FLAG_CLICKABLE);   /* the island's own middle (clip origin = the island's top-left) */
    ils_apply();
}

/* ---- the lyric list: a window onto the song's lines, drawn by a handful of recycled labels ------------------------------------------------------------------
 * Nothing here is a real scrolling column: each line has a fixed place in the list (off[]), `pos` is a float "which line is in the middle", and every frame the few labels
 * that are in view are put where pos says and faded by how far they are from it. A new current line just glides pos to it (slow ease), so brightness, size and place all move
 * together and no layout is ever computed. Fetching/measuring the lines happens once, when they arrive, apart from any show/hide animation. */
#define LL_MAX 300
#define LYP 12
typedef struct {
    lv_obj_t *sc, *ph, *msg, *lab[LYP]; lv_point_precise_t pts[3][20]; int idx[LYP], cur_f[LYP];
    int n, mn, cur, st, big, vis, dirty, w, vh; float my; unsigned gen; const lv_font_t *fs, *fc; float pos; float off[LL_MAX], hh[LL_MAX];
    float wc, v, vs; int follow, drag; uint32_t mt;   /* the art mode's camera: centre (px in the list), speed (px/s), smoothed finger speed, 'following the song' flag, finger down, last move time */
} lyl_t;
static lyl_t g_li, g_lb;   /* the island's, the art mode's */
static int lyl_alive(const lyl_t *L){ return L->sc && lv_obj_is_valid(L->sc); }
static float lyl_mid(const lyl_t *L, float p){ if(L->n <= 0) return 0; if(p < 0) p = 0; if(p > L->n - 1) p = L->n - 1; int i = (int)p; float f = p - i; if(i >= L->n - 1) return L->off[L->n - 1]; return L->off[i] + (L->off[i + 1] - L->off[i]) * f; }
static uint32_t lyl_mix(uint32_t a, uint32_t b, int t){ int r = ((a >> 16 & 255) * (255 - t) + (b >> 16 & 255) * t) / 255, g = ((a >> 8 & 255) * (255 - t) + (b >> 8 & 255) * t) / 255, bl = ((a & 255) * (255 - t) + (b & 255) * t) / 255; return (uint32_t)(r << 16 | g << 8 | bl); }
static const char *lyl_txt(int i){ const char *t = lyrsvc_line(i); return t[0] ? t : "..."; }   /* an empty line (a break in the song) shows three dots */
static int lyl_cam_idx(const lyl_t *L){ int a = 0, b = L->n - 1; while(a < b){ int m = (a + b + 1) / 2; if(L->off[m] <= L->wc) a = m; else b = m - 1; } return a; }
static void lyl_render(lyl_t *L){
    if(!lyl_alive(L) || L->n <= 0) return;
    float mid = L->big ? L->wc : lyl_mid(L, L->pos); int fl = L->big ? lyl_cam_idx(L) : (int)floorf(L->pos); if(fl < 0) fl = 0;
    int lo = fl - LYP / 2 + 1, hi = fl + LYP / 2; if(lo < 0) lo = 0; if(hi > L->n - 1) hi = L->n - 1;
    int used[LYP]; for(int k = 0; k < LYP; k++) used[k] = 0;
    for(int i = lo; i <= hi; i++){
        int k = i % LYP; lv_obj_t *l = L->lab[k]; used[k] = 1;
        float d = (float)i - L->pos; if(d < 0) d = -d;
        float cy = L->vh / 2.f + L->off[i] - mid;   /* px from the window's top (off[] is in px too) */
        int cur = d < .5f, fresh = L->idx[k] != i;
        const lv_font_t *f = L->big ? L->fc : (cur ? L->fc : L->fs);
        if(fresh){ L->idx[k] = i; lv_label_set_text(l, lyl_txt(i)); L->cur_f[k] = -1; }
        if(L->cur_f[k] != cur){ L->cur_f[k] = cur; lv_obj_set_style_text_font(l, f, 0); if(!L->big) lv_obj_set_height(l, f->line_height); }
        int h = L->big ? (int)L->hh[i] : f->line_height;
        lv_obj_set_pos(l, 0, (int)(cy - h / 2.f));
        float t = d > 1 ? 1 : d; int o;
        if(L->big){ o = (int)(255 - t * 135); float ez = L->vh * .24f, ed = cy < L->vh - cy ? cy : L->vh - cy; float fe = ed <= 0 ? 0 : ed >= ez ? 1 : ed / ez; if(!cur) o = (int)(o * fe * fe * (3 - 2 * fe)); }   /* (the playing line keeps its full white, even scrolled to the edge) */   /* the text itself fades toward the top and bottom edges; the picture stays as it is */
        else o = d <= 1 ? (int)(255 - 105 * d) : d <= 2 ? (int)(150 - 70 * (d - 1)) : d <= 2.6f ? (int)(80 * (1 - (d - 2) / .6f)) : 0;
        lv_obj_set_style_text_opa(l, (lv_opa_t)(o < 0 ? 0 : o > 255 ? 255 : o), 0);
        lv_obj_set_style_text_color(l, C(L->big ? 0xffffff : lyl_mix(K_LIGHT, K_MUTE, (int)(t * 255))), 0);
        if(o <= 0) lv_obj_add_flag(l, LV_OBJ_FLAG_HIDDEN); else lv_obj_remove_flag(l, LV_OBJ_FLAG_HIDDEN);
    }
    for(int k = 0; k < LYP; k++) if(!used[k]){ L->idx[k] = -1; lv_obj_add_flag(L->lab[k], LV_OBJ_FLAG_HIDDEN); }
    L->dirty = 0;
}
static void lyl_phys_wake(void);
static void lyl_pos_exec(void *var, int32_t v){ lyl_t *L = (lyl_t *)var; L->pos = v / 1000.f; if(L->big) lyl_phys_wake(); lyl_render(L); }   /* the camera follows `pos`: it must be running while pos glides, or the camera stops at the first tick of a move that has not started yet and only every other line moves it */
static void lyl_make(lyl_t *L, lv_obj_t *parent, float x, float y, float w, float h, int fsz, int fcz, int big){
    lv_anim_delete(L, lyl_pos_exec); memset(L, 0, sizeof *L); L->big = big; L->fs = FN(fsz, big ? 700 : 600); L->fc = FN(fcz, 700); L->cur = -2; L->gen = ~0u; L->st = -1; L->w = S(w); L->vh = S(h);
    lv_obj_t *sc = lv_obj_create(parent); L->sc = sc; lv_obj_remove_style_all(sc); lv_obj_set_pos(sc, S(x), S(y)); lv_obj_set_size(sc, S(w), S(h));
    lv_obj_clear_flag(sc, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);   /* never takes a touch: a tap goes to the art / the island underneath */
    for(int k = 0; k < LYP; k++){
        lv_obj_t *l = lv_label_create(sc); L->lab[k] = l; L->idx[k] = -1; lv_obj_set_width(l, L->w); lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
        lv_label_set_long_mode(l, big ? LV_LABEL_LONG_WRAP : LV_LABEL_LONG_DOT); lv_obj_add_flag(l, LV_OBJ_FLAG_HIDDEN); lv_obj_remove_flag(l, LV_OBJ_FLAG_CLICKABLE);
    }
}
static void lyl_ph_len(void *v, int32_t n){ lv_obj_t *ln = (lv_obj_t *)v; lv_line_set_points(ln, (const lv_point_precise_t *)lv_obj_get_user_data(ln), (uint32_t)n); }   /* the wave is drawn further, not stretched */
#define lyl_ph_opa lyl_ph_len
static void lyl_ph_clear(lyl_t *L){
    if(L->ph){ for(uint32_t c = 0; c < lv_obj_get_child_count(L->ph); c++) lv_anim_delete(lv_obj_get_child(L->ph, c), lyl_ph_len); if(lv_obj_is_valid(L->ph)) lv_obj_delete(L->ph); L->ph = NULL; }
    if(L->msg){ if(lv_obj_is_valid(L->msg)) lv_obj_delete(L->msg); L->msg = NULL; }
}
static void lyl_placeholder(lyl_t *L){   /* three wavy lines breathing, while the lyrics are being looked for */
    L->ph = lv_obj_create(L->sc); lv_obj_remove_style_all(L->ph); lv_obj_set_size(L->ph, L->w, L->vh); lv_obj_set_pos(L->ph, 0, 0); lv_obj_clear_flag(L->ph, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_opa_layered(L->ph, 250, 0);   /* the three waves are rendered together as ONE picture, then blended, so where their rounded segments overlap nothing shows through while they fade */
    static const float wf[3] = { .55f, .78f, .42f }; int gap = L->big ? S(46) : S(26);
    for(int j = 0; j < 3; j++){
        float W = L->w * wf[j], A = L->big ? S(6) : S(4);
        for(int i = 0; i < 20; i++){ L->pts[j][i].x = (lv_value_precise_t)(i * W / 19); L->pts[j][i].y = (lv_value_precise_t)(A + A * sinf(i * (6.f * 3.14159265f / 19.f) + j)); }
        lv_obj_t *ln = lv_line_create(L->ph); lv_obj_set_user_data(ln, L->pts[j]); lv_line_set_points(ln, L->pts[j], 20); lv_obj_set_style_line_width(ln, L->big ? S(7) : S(5), 0); lv_obj_set_style_line_rounded(ln, true, 0);
        lv_obj_set_style_line_color(ln, C(0xffffff), 0); lv_obj_set_pos(ln, (int)((L->w - W) / 2), L->vh / 2 + (j - 1) * gap - (int)A); lv_obj_remove_flag(ln, LV_OBJ_FLAG_CLICKABLE);
        lv_anim_t an; lv_anim_init(&an); lv_anim_set_var(&an, ln); lv_anim_set_exec_cb(&an, lyl_ph_len); lv_anim_set_values(&an, 4 + j * 2, 20); lv_anim_set_duration(&an, 1300 + j * 350); lv_anim_set_playback_duration(&an, 1300 + j * 350);
        lv_anim_set_delay(&an, j * 300); lv_anim_set_repeat_count(&an, LV_ANIM_REPEAT_INFINITE); lv_anim_set_path_cb(&an, lv_anim_path_ease_in_out); lv_anim_start(&an);
    }
}
static void lyl_sync(lyl_t *L){   /* the lines on offer changed (a new song, a finished fetch): measure them once, here, never during an animation */
    if(!lyl_alive(L)) return;
    unsigned g = lyrsvc_gen(); int st = lyrsvc_state(); if(L->gen == g && L->st == st) return;
    L->gen = g; L->st = st; L->cur = -2; L->n = 0; lv_anim_delete(L, lyl_pos_exec); lyl_ph_clear(L); L->wc = 0; L->v = L->vs = 0; L->follow = 1; L->drag = 0;
    for(int k = 0; k < LYP; k++){ L->idx[k] = -1; lv_obj_add_flag(L->lab[k], LV_OBJ_FLAG_HIDDEN); }
    if(st == LYS_SYNCED){
        int n = lyrsvc_lines(); if(n > LL_MAX) n = LL_MAX;
        if(!L->big) for(int i = 0; i < n; i++){ L->hh[i] = (float)(L->fs->line_height + 2); L->off[i] = (float)i * S(27); }
        L->mn = L->big ? 0 : n; L->my = 0;   /* the art mode's lines are measured a few per tick (lyl_measure), never all at once */
        L->n = n; L->dirty = 1;
    } else if(st == LYS_SEARCHING){ lyl_placeholder(L); }
    else {
        const char *m = st == LYS_PLAIN ? tr("Lyrics aren't timed") : "...";   /* nothing to show: three dots, no sentence */
        lv_obj_t *l = lv_label_create(L->sc); L->msg = l; lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP); lv_obj_set_width(l, L->w); lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_text_font(l, L->big ? L->fc : L->fs, 0); lv_obj_set_style_text_color(l, C(L->big ? 0xffffff : K_MUTE), 0); lv_label_set_text(l, m); lv_obj_remove_flag(l, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_align(l, LV_ALIGN_CENTER, 0, 0);
    }
}
static void lyl_measure(lyl_t *L, int budget){
    if(!lyl_alive(L) || !L->big) return;
    int gap = S(18), e = L->mn + budget; if(e > L->n) e = L->n;
    for(; L->mn < e; L->mn++){
        int i = L->mn; const char *t = lyl_txt(i); lv_point_t sz; lv_text_get_size(&sz, t, L->fc, 0, 0, L->w, LV_TEXT_FLAG_NONE);
        L->hh[i] = (float)sz.y; L->off[i] = L->my + sz.y / 2.f; L->my += sz.y + gap;
    }
}
/* the art mode's camera is a small physical thing: it follows the highlighted line with a critically damped spring, a finger drags it 1:1, a flick keeps coasting and slows by friction,
 * and past the first/last line it is pulled back by a spring. Everything else (which line is bright, where each line sits) still comes from `pos` and off[]. */
static lv_timer_t *g_lph; static uint32_t g_lph_t; static int g_lph_run;
static int lyl_phys_step(lyl_t *L, float dt){
    if(L->drag || L->n <= 0) return L->drag;
    float lo = L->off[0], hi = L->off[L->n - 1]; int mov = 0;
    if(L->follow){
        float T = lyl_mid(L, L->pos), w = 14.f, a = w * w * (T - L->wc) - 2 * w * L->v;
        L->v += a * dt; L->wc += L->v * dt;
        if(fabsf(T - L->wc) > .4f || fabsf(L->v) > 4.f) mov = 1; else { L->wc = T; L->v = 0; }
    } else {
        L->v *= expf(-3.2f * dt);
        if(L->wc < lo) L->v += (140.f * (lo - L->wc) - 16.f * L->v) * dt; else if(L->wc > hi) L->v += (140.f * (hi - L->wc) - 16.f * L->v) * dt;
        L->wc += L->v * dt;
        if(fabsf(L->v) > 6.f || L->wc < lo - .5f || L->wc > hi + .5f) mov = 1; else L->v = 0;
    }
    return mov;
}
static void lyl_phys_cb(lv_timer_t *t){
    lyl_t *L = &g_lb; if(!lyl_alive(L) || !L->big || L->n <= 0 || L->mn < L->n){ g_lph_run = 0; lv_timer_pause(t); return; }
    uint32_t now = lv_tick_get(); float dt = (now - g_lph_t) / 1000.f; g_lph_t = now; if(dt > .05f) dt = .05f; if(dt <= 0) return;
    int mov = lyl_phys_step(L, dt); lyl_render(L); if(!mov && !lv_anim_get(L, lyl_pos_exec)){ g_lph_run = 0; lv_timer_pause(t); }
}
static void lyl_phys_kick(void){ if(!g_lph) g_lph = lv_timer_create(lyl_phys_cb, 16, NULL); else lv_timer_resume(g_lph); g_lph_t = lv_tick_get(); g_lph_run = 1; }
static void lyl_phys_wake(void){ if(!g_lph_run) lyl_phys_kick(); }
static int lyl_scrollable(const lyl_t *L){ return lyl_alive(L) && L->big && L->n > 0 && L->mn >= L->n; }
static void lyl_drag(lyl_t *L, float dy){   /* the finger moved dy px (down = +): the list follows it, and the song no longer pulls the camera */
    if(!lyl_scrollable(L)) return;
    uint32_t now = lv_tick_get(); float dt = L->mt ? (now - L->mt) / 1000.f : 0; L->mt = now;
    L->follow = 0; L->drag = 1; float d = -dy, lo = L->off[0], hi = L->off[L->n - 1];
    if((L->wc < lo && d < 0) || (L->wc > hi && d > 0)) d *= .35f;   /* past the ends it gets heavy */
    L->wc += d; if(dt > .002f && dt < .2f) L->vs = L->vs * .6f + (d / dt) * .4f;
    lyl_render(L);
}
static void lyl_release(lyl_t *L){
    if(!lyl_scrollable(L)) return;
    L->drag = 0; L->v = (lv_tick_get() - L->mt < 90) ? L->vs : 0; L->vs = 0; L->mt = 0; lyl_phys_kick();
}
static void lyl_update(lyl_t *L, int idx, int visible){
    if(!lyl_alive(L) || L->n <= 0) return;
    if(L->mn < L->n){ if(visible) lyl_measure(L, L->n); else lyl_measure(L, 14); if(L->mn < L->n) return; L->dirty = 1; }
    if(idx != L->cur){
        int first = L->cur == -2, old = L->cur; L->cur = idx; float tgt = idx < 0 ? 0.f : (float)idx; lv_anim_delete(L, lyl_pos_exec);
        if(L->big && !first && !L->follow && !L->drag && visible){   /* the list was scrolled away: it comes back to the song only if the line that was playing, or the new one, is on screen right now */
            int on = 0; for(int k = 0; k < 2; k++){ int j = k ? idx : old; if(j >= 0 && j < L->n){ float y = L->vh / 2.f + L->off[j] - L->wc; if(y > 0 && y < L->vh) on = 1; } }
            if(on){ L->follow = 1; lyl_phys_kick(); }
        }
        if(first || !visible){ L->pos = tgt; L->dirty = 1; if(L->big && L->follow){ L->wc = lyl_mid(L, tgt); L->v = 0; } }
        else { lv_anim_t an; lv_anim_init(&an); lv_anim_set_var(&an, L); lv_anim_set_exec_cb(&an, lyl_pos_exec); lv_anim_set_values(&an, (int32_t)(L->pos * 1000), (int32_t)(tgt * 1000));
               lv_anim_set_duration(&an, 750); lv_anim_set_path_cb(&an, lv_anim_path_ease_in_out); lv_anim_start(&an); if(L->big) lyl_phys_kick(); }
    }
    if(visible && (L->dirty || !L->vis)) lyl_render(L);
    L->vis = visible;
}
void u2_now_lyrics_tick(void){
    ils_settle();
    int idx = lyrsvc_state() == LYS_SYNCED ? lyrsvc_index() : -1;
    if(lyl_alive(&g_li)){ int vis = g_nlyc && lv_obj_is_valid(g_nlyc) && !lv_obj_has_flag(g_nlyc, LV_OBJ_FLAG_HIDDEN); lyl_sync(&g_li); lyl_update(&g_li, idx, vis); }
    if(lyl_alive(&g_lb)){ int vis = g_nbig && lv_obj_is_valid(g_nbig) && !lv_obj_has_flag(g_nbig, LV_OBJ_FLAG_HIDDEN); lyl_sync(&g_lb); lyl_update(&g_lb, idx, vis); }
}
static int lyr_scroll_ok(void){ return g_nhide && g_nbig && lv_obj_is_valid(g_nbig) && !lv_obj_has_flag(g_nbig, LV_OBJ_FLAG_HIDDEN) && lv_obj_get_style_opa_layered(g_nbig, 0) > 128 && lyl_scrollable(&g_lb); }
static void lyr_scroll_drag(int dy){ lyl_drag(&g_lb, (float)dy); }
static void lyr_scroll_end(void){ lyl_release(&g_lb); }
static void lyr_big_make(lv_obj_t *root){   /* the art mode's veil and list (hidden until the cover is bare) */
    g_nbig = lv_obj_create(root); lv_obj_remove_style_all(g_nbig); lv_obj_set_size(g_nbig, 360, 360); lv_obj_set_pos(g_nbig, 0, 0);
    lv_obj_clear_flag(g_nbig, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE); lv_obj_set_style_opa_layered(g_nbig, 0, 0); lv_obj_add_flag(g_nbig, LV_OBJ_FLAG_HIDDEN);
    R_(g_nbig, 0, 0, 500, 500, 0, 0x000000, 140);
    lyl_make(&g_lb, g_nbig, 38, 0, 424, 500, 36, 36, 1);   /* the whole screen tall: the lines run off the top and bottom edges, not out of a box */
}
static void lyr_island_make(lv_obj_t *box){   /* the island's lyrics: a window onto the list, hidden until the island is wide */
    g_nlyc = lv_obj_create(box); lv_obj_remove_style_all(g_nlyc); lv_obj_set_size(g_nlyc, 360, 360); lv_obj_set_pos(g_nlyc, 0, 0);
    lv_obj_clear_flag(g_nlyc, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lyl_make(&g_li, g_nlyc, 95, 320, 310, 140, 17, 25, 0);
}
static void sheet_ev(lv_event_t *e){
    lv_event_code_t c = lv_event_get_code(e); lv_indev_t *in = lv_indev_active(); if(!in || !g_nbox) return;
    if(c == LV_EVENT_PRESSED || c == LV_EVENT_PRESSING) g_gest_t = lv_tick_get();
    lv_point_t p; lv_indev_get_point(in, &p);
    if(c == LV_EVENT_PRESSED){ fprintf(stderr, "u2pull press seek=%d spend=%d hold=%d hsup=%d npull=%d hide=%d\n", g_seeking, g_spend, g_hold, g_hsup, g_npull, g_nhide); fflush(stderr); g_hsup = 0; g_shdown = 1; g_ngy0 = p.y; g_ngx0 = p.x; g_nsy = p.y; g_nsx = p.x; g_nmv = 0; g_npt = lv_tick_get(); lv_anim_delete(NULL, pull_exec); if(g_npull) pull_cleanup(); g_lyr_drag = 0; }
    else if(c == LV_EVENT_PRESSING){
        int h = g_nsy - p.y;
        if(h > 8 || h < -8 || p.x - g_nsx > 8 || g_nsx - p.x > 8) g_nmv = 1;
        if(g_seeking || g_spend || g_hold || g_hsup || (!mouse_free() && !mouse_mine(M_NOWPULL, g_nbox))){ if(!g_nmv){ fprintf(stderr, "u2pull blocked seek=%d spend=%d hold=%d hsup=%d\n", g_seeking, g_spend, g_hold, g_hsup); fflush(stderr); } g_nmv = 1; if(g_npull) pull_cleanup(); return; }   /* a ring scrub or hold-adjust owns this finger: it never drags the queue up */
        if(!g_npull && g_lyr_drag == 0){   /* a sideways drag on the island: swipe left for the lyrics, right to give them back */
            int dx = p.x - g_nsx, ax = dx < 0 ? -dx : dx, ay = h < 0 ? -h : h;
            if(ax > 14 && ax > ay * 1.3f && ((dx < 0 && !LYR_ON) || (dx > 0 && LYR_ON)) && mouse_claim(M_NOWPULL, g_nbox)){ g_lyr_drag = dx < 0 ? 1 : 2; g_isl_k.pin = g_isl_w.pin = 0; g_isl_k.pt = g_isl_w.pt = lv_tick_get(); if(g_lyr_drag == 1) lyr_squiggle_make(); ils_run(); }
        }
        if(g_lyr_drag){   /* the finger and the island move together, 1:1 */
            float pr = (g_lyr_drag == 1 ? (g_nsx - p.x) : (p.x - g_nsx)) / (float)S(ISL_TRAVEL); if(pr < 0) pr = 0; if(pr > 1) pr = 1;
            if(g_lyr_drag == 1) spr_pin(&g_isl_k, pr); else { spr_pin(&g_isl_k, 1 - pr); spr_pin(&g_isl_w, 1 - pr); }
            ils_apply();
        }
        if(g_lyr_drag == 0 && h > 0 && !g_npull && mouse_claim(M_NOWPULL, g_nbox)){   /* pull starts: build the queue sheet below the screen */
            g_npull = 1;
            g_qov = qwin_create(g_nroot); lv_obj_add_event_cb(g_qov, qov_del, LV_EVENT_DELETE, NULL);
        }
        if(g_npull) pull_apply(h);
    } else if(c == LV_EVENT_RELEASED || c == LV_EVENT_PRESS_LOST){
        g_shdown = 0; mouse_release(M_NOWPULL, g_nbox);
        if(g_lyr_drag){   /* let go: past a seventh of the way the island goes where the finger was heading, otherwise it springs back; the spring keeps the finger's speed */
            int fwd = g_lyr_drag == 1; float pr = fwd ? (g_nsx - p.x) / (float)S(ISL_TRAVEL) : (p.x - g_nsx) / (float)S(ISL_TRAVEL);
            g_lyr_drag = 0; int go = pr > ISL_COMMIT; ils_to(fwd ? go : !go); return;
        }
        if(!g_npull) return;
        int h = -g_ndy; float hc = h / 0.72f; int commit = hc > 90 || (lv_tick_get() - g_npt < 350 && hc > 60);   /* a short flick up opens it too */
        lv_anim_t an; lv_anim_init(&an); lv_anim_set_exec_cb(&an, pull_exec); lv_anim_set_var(&an, g_nbox);
        lv_anim_set_values(&an, h, commit ? 360 : 0); lv_anim_set_duration(&an, commit ? 260 : 220);
        lv_anim_set_path_cb(&an, lv_anim_path_ease_out);
        lv_anim_set_completed_cb(&an, commit ? pull_done_commit : pull_done_cancel); lv_anim_start(&an);
    } else if(c == LV_EVENT_CLICKED){   /* a tap on the song sheet opens the artist's page; the queue takes a real pull up */
        if(LYR_ON) return;   /* in the lyrics view a tap does nothing here */
        if(!g_nmv && g_nartl && lv_obj_is_valid(g_nartl)) pulse(g_nartl, 40);
        if(!g_nmv && A && A->open_artist && D && D->now >= 0){ int ai_ = art_for_credit(D->songs[D->now].artist); if(ai_ >= 0) A->open_artist(ai_); }
    }
}
static void cbtn(lv_obj_t *p, float x, float y, float d, uint32_t bg, int opa, const char *ic, int px, float ix, float iy, uint32_t icol, lv_event_cb_t cb){
    const lv_image_dsc_t *sp = u2_sprite(ic, S(d));   /* a theme's joined button: disc and glyph are one picture */
    if(sp){ lv_obj_t *im = skin_sprite(p, ic, S(d), S(x), S(y)); if(im){ lv_obj_add_flag(im, LV_OBJ_FLAG_CLICKABLE); hit(im, cb, NULL); return; } }
    lv_obj_t *b = R_(p, x, y, d, d, -1, bg, opa); IC_(p, ic, px, ix, iy, icol); hit(b, cb, NULL);
}
static void now_build(void){
    lv_obj_t *root = g_nroot;
    lv_anim_delete(NULL, pull_exec); g_qov = NULL; g_nbox = NULL; g_npull = 0; g_ndy = 0; g_nmv = 0;   /* a rebuild mid-pull must not leave stale pointers */
    int newsong = g_nsong != D->now || g_nser != D->now_ser; g_ndark = cur_dark_cover();
    int keep_hide = g_nhide;   /* a new song (or the cover's colours arriving) rebuilds the page: art mode stays as it was */
    lv_obj_clean(root); g_ninfo = g_nsq = g_nsh = g_nlyc = g_nclip = g_nbig = NULL; if(g_lyr_drag){ int tg = g_lyr_drag == 1 ? g_isl_k.x > ISL_COMMIT : g_isl_k.x >= 1 - ISL_COMMIT; g_lyr_drag = 0; ils_to(tg); }   /* a rebuild mid-swipe must not strand the island half-way: the drag's release will never arrive */
    memset(&g_li, 0, sizeof g_li); memset(&g_lb, 0, sizeof g_lb); g_nknob = NULL; g_nseek = NULL; g_ndot = NULL; g_nlA = g_nlB = g_nclk = g_nplic = NULL; g_nsong = D->now; g_nser = D->now_ser; g_nchg = lv_tick_get(); g_sdown = g_shdown = 0; g_hsup = 0; g_hold = 0;
    const u2_song *s = D->now >= 0 ? &D->songs[D->now] : NULL;
    root_bg(root, u2r()->bg); { (void)u2r(); const u2_img_t *nb = bd_get("now"); if(nb && (nb != &g_ta.bg || !s)){ lv_obj_t *im = lv_image_create(root); lv_image_set_src(im, &nb->d); lv_image_set_pivot(im, 0, 0); lv_image_set_scale_x(im, 256 * 360 / nb->d.header.w); lv_image_set_scale_y(im, 256 * 360 / nb->d.header.h); lv_obj_set_pos(im, 0, 0); lv_obj_remove_flag(im, LV_OBJ_FLAG_CLICKABLE); } }
    g_nart = ART_(root, s ? s->g : NULL, 0, 0, 500, 500, 0);
    if(g_nart && !s){ const u2_img_t *nb2 = bd_get("now"); if(nb2) lv_obj_add_flag(g_nart, LV_OBJ_FLAG_HIDDEN); }   /* nothing playing: the grey stand-in cover must not hide the theme's own picture */
    if(g_nart){ g_nbase = lv_image_get_src(g_nart); lv_obj_add_event_cb(g_nart, nart_del, LV_EVENT_DELETE, NULL); if(s){ const lv_image_dsc_t *hi = u2dev_hi(); if(hi) lv_image_set_src(g_nart, hi); }
        }
    lv_obj_t *seek = lv_obj_create(root); lv_obj_remove_style_all(seek); lv_obj_set_size(seek, 360, 360); lv_obj_set_pos(seek, 0, 0);
    lv_obj_clear_flag(seek, LV_OBJ_FLAG_SCROLLABLE); lv_obj_add_flag(seek, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(seek, now_arc_cb, LV_EVENT_ALL, NULL); g_nseek = seek;
    /* progress ring: r238, 6px track + 6px progress from 12 o'clock, knob r10 */
    lv_obj_t *arc = lv_arc_create(root); g_narc = arc; g_seeking = 0; lv_obj_remove_style_all(arc);
    lv_obj_set_size(arc, S(476) + S(6), S(476) + S(6)); lv_obj_set_pos(arc, S(250) - (S(476) + S(6)) / 2, S(250) - (S(476) + S(6)) / 2);
    lv_arc_set_rotation(arc, 270); lv_arc_set_bg_angles(arc, 0, 360); lv_arc_set_range(arc, 0, 1000);
    int pct = s && s->dur_s ? (D->pos_s * 1000) / s->dur_s : 0; if(newsong){ g_pbase_s = D->pos_s; g_ptp = lv_tick_get(); nphys_reset(); } else { g_pv = nphys_play_target(); g_pvv = 0; (void)pct; } lv_arc_set_value(arc, (int)g_pv);   /* coming back to this screen: the ring starts exactly where the song is, so there is nothing to tween */
    lv_obj_set_style_radius(arc, LV_RADIUS_CIRCLE, LV_PART_KNOB);
    lv_obj_set_style_arc_width(arc, S(10), LV_PART_MAIN); lv_obj_set_style_arc_color(arc, C(u2r()->a2), LV_PART_MAIN); u2_bind(arc, 3, 7, 0); lv_obj_set_style_arc_opa(arc, 77, LV_PART_MAIN);   /* the two-tone ring: track = main at 30% */
    lv_obj_set_style_arc_width(arc, S(10), LV_PART_INDICATOR); g_nacc = u2r()->a1; lv_obj_set_style_arc_color(arc, C(g_nacc), LV_PART_INDICATOR); u2_bind(arc, 4, 6, 0);
    lv_obj_set_style_bg_color(arc, C(knob_ink(u2r()->a1, u2r()->a2)), LV_PART_KNOB); u2_bind(arc, 6, 6, 7); lv_obj_set_style_bg_opa(arc, LV_OPA_COVER, LV_PART_KNOB);
    lv_obj_set_style_pad_all(arc, S(4), LV_PART_KNOB);
    g_nknob = u2_sprite("rimknob", U2W_RIMKNOB) ? skin_sprite(root, "rimknob", U2W_RIMKNOB, 0, 0) : NULL;
    if(g_nknob){ lv_obj_set_style_bg_opa(arc, LV_OPA_TRANSP, LV_PART_KNOB); lv_obj_remove_flag(g_nknob, LV_OBJ_FLAG_CLICKABLE); knob_sync(); }   /* a theme's dot rides the ring instead */
    lv_obj_remove_flag(arc, LV_OBJ_FLAG_CLICKABLE);
    /* clock/battery pill */
    char t[16]; clock_str(t, sizeof t);
    skin_box(R_(root, 181, 36, 138, 48, 24, OVC_, OVA_), "clockpill");
    g_nclk = clk_reg(T_(root, t, 19, 600, OVT_, LV_OPA_COVER, 193, 48.5f, 62, 23, LV_TEXT_ALIGN_LEFT)); g_nmin = D->min;
    bat_make(root, 255, 48);
    /* transport */
    cbtn(root, 60, 220, 89, OVC_, OVA_, "prev", 43, 74.5f, 234.5f, OVT_, act_prev); g_npvic = lv_obj_get_child(root, -1);
    cbtn(root, 351, 220, 89, OVC_, OVA_, "next", 43, 365.5f, 234.5f, OVT_, act_next); g_nnxic = lv_obj_get_child(root, -1);
    cbtn(root, 189, 189, 122, OVC_, OVA_, D->playing ? "pause" : "play", 50, 215, 215, OVT_, act_toggle);   /* the island's darkness (K_BG at 235) with a white icon */
    g_nplic = lv_obj_get_child(root, -1); g_nplaying = D->playing; g_nplsk = u2_sprite(D->playing ? "pause" : "play", S(122)) != NULL;
    /* info sheet: follows the finger upward (the queue opens when it is dragged far enough, or tapped) */
    lv_obj_t *box = lv_obj_create(root); lv_obj_remove_style_all(box); lv_obj_set_size(box, 360, 360); lv_obj_set_pos(box, 0, 0);
    lv_obj_clear_flag(box, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    g_nbox = box; lv_obj_add_event_cb(box, nbox_del, LV_EVENT_DELETE, NULL); hint_arm(H_NPISL, box, HK_ISL, 0);
    lv_obj_t *sh = R_(box, 122, 318, 256, 222, 35, OVC_, OVA_);   /* 40 taller than what shows: its rounded bottom corners sit below the panel, so the bottom edge is square and only the top corners are round */ skin_box(sh, "npbox");
    if(!s){ T_(box, tr("Nothing playing"), 25, 700, OVT_, LV_OPA_COVER, 125, 350, 250, 34, LV_TEXT_ALIGN_CENTER);
            T_(box, tr("Pick a song in Music"), 19, 500, OVM_, LV_OPA_COVER, 125, 392, 250, 26, LV_TEXT_ALIGN_CENTER);
            lv_obj_set_style_bg_opa(arc, LV_OPA_TRANSP, LV_PART_KNOB); lv_obj_set_style_arc_opa(arc, LV_OPA_TRANSP, LV_PART_INDICATOR); }
    lv_obj_set_style_radius(sh, S(35), 0);
    hint_arm(H_UP, sh, HK_Y, -S(26));   /* the island alone nudges up (not the whole page) */
    lv_obj_add_flag(sh, LV_OBJ_FLAG_CLICKABLE); lv_obj_clear_flag(sh, LV_OBJ_FLAG_GESTURE_BUBBLE);
    lv_obj_add_event_cb(sh, sheet_ev, LV_EVENT_ALL, NULL);
    if(s){
        lv_obj_t *clip = lv_obj_create(box); lv_obj_remove_style_all(clip); lv_obj_set_pos(clip, S(122), S(318)); lv_obj_set_size(clip, S(256), S(222)); lv_obj_clear_flag(clip, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_radius(clip, S(35), 0); lv_obj_set_style_clip_corner(clip, true, 0); g_nclip = clip;   /* the island's own shape: what slides out of it is wiped, not faded */
        lv_obj_t *info = lv_obj_create(clip); lv_obj_remove_style_all(info); lv_obj_set_size(info, 360, 360); lv_obj_set_pos(info, -S(122), -S(318)); lv_obj_clear_flag(info, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE); g_ninfo = info;
        char a[12], b[12]; int left = s->dur_s - D->pos_s;
        snprintf(a, sizeof a, "%d:%02d", D->pos_s / 60, D->pos_s % 60); snprintf(b, sizeof b, "-%d:%02d", left / 60, left % 60);
        {   /* a long title wraps onto a second line (there is room) instead of being cut; it only shrinks a little first */
            float css = 29; const float lim = S(250) - 2;
            for(; css > 24; css -= 1){ const lv_font_t *f = FN(css, 700); if(lv_text_get_width(s->title, strlen(s->title), f, 0) <= lim) break; }
            const lv_font_t *f = FN(css, 700); int one = lv_text_get_width(s->title, strlen(s->title), f, 0) <= lim;
            if(one) T_(info, s->title, css, 700, OVT_, LV_OPA_COVER, 125, 342, 250, 38, LV_TEXT_ALIGN_CENTER);
            else {
                const lv_font_t *f2 = FN(23, 700); int lh = f2->line_height;
                lv_obj_t *l = lv_label_create(info); lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
                lv_obj_set_style_text_font(l, f2, 0); lv_obj_set_style_text_color(l, C(OVT_), 0); lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
                lv_label_set_text(l, s->title); lv_obj_set_size(l, S(250), lh * 2);   /* two lines, then "..." only if it is longer than that */
                lv_obj_set_pos(l, S(125), S(380) - lh * 2);   /* its bottom stays where the one-line title's did: above the artist */
            }
        }
        { float tw = lv_text_get_width(s->artist, strlen(s->artist), FN(23, 500), 0) / 0.72f; if(tw > 214) tw = 214;
          g_nartl = T_(info, s->artist, 23, 500, OVM_, LV_OPA_COVER, 125 - 8, 382, 250, 28, LV_TEXT_ALIGN_CENTER);
          { lv_obj_t *ch = IC_(info, "chev", 16, 250 - 8 + tw / 2 + 6, 388, OVM_); if(ch) hint_arm(H_CHA, ch, HK_SCALE, 110); } }   /* a chevron after the artist: this opens their page */
        g_nlA = T_(info, a, 19, 600, tow_(OVM_, .35f), LV_OPA_COVER, 152, 418, 60, 26, LV_TEXT_ALIGN_LEFT);
        g_nlB = T_(info, b, 19, 600, OVM_, LV_OPA_COVER, 288, 418, 60, 26, LV_TEXT_ALIGN_RIGHT);
        g_nsh = sh; lyr_island_make(box); lyr_big_make(root); ils_apply();   /* always built, shown by the springs: a rebuild never snaps the island */
    }
    if(s && g_narc){   /* the progress dot stays grabbable where the info island lies over the ring: a transparent catcher ABOVE everything, answering only near the dot */
        lv_obj_t *dc = lv_obj_create(root); lv_obj_remove_style_all(dc); lv_obj_set_size(dc, 360, 360); lv_obj_set_pos(dc, 0, 0); lv_obj_clear_flag(dc, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_flag(dc, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_ADV_HITTEST); lv_obj_clear_flag(dc, LV_OBJ_FLAG_GESTURE_BUBBLE);
        lv_obj_add_event_cb(dc, dotcatch_hit, LV_EVENT_HIT_TEST, NULL); lv_obj_add_event_cb(dc, now_arc_cb, LV_EVENT_ALL, NULL); g_ndot = dc;
    }
    g_nhide = keep_hide;
    if(g_nhide){   /* art mode carried over: everything but the cover is out at once, the big lyrics are in */
        for(uint32_t i = 0; i < lv_obj_get_child_count(g_nroot); i++){
            lv_obj_t *ch = lv_obj_get_child(g_nroot, i); if(ch == g_nart || ch == g_nseek || ch == g_nbig || ch == g_ndot) continue;
            lv_obj_set_style_opa(ch, 0, 0); lv_obj_add_flag(ch, LV_OBJ_FLAG_HIDDEN);
        }
        if(g_nbig && lv_obj_is_valid(g_nbig) && lyr_on()){ lv_obj_remove_flag(g_nbig, LV_OBJ_FLAG_HIDDEN); lv_obj_set_style_opa_layered(g_nbig, 255, 0); }
    }
    { int tn = ((int)lrintf(g_th * 10.f) % 3600 + 3600) % 3600; if(g_nart && tn){ g_nang = tn; (void)nspin_bind(); } }   /* a rebuilt screen (wake from sleep) shows the disc at the angle it had, not upright */
    nspin_update();
}
void u2_now_unstick(void){   /* a half-pulled queue sheet / gesture whose release never came: let go of it (the 1 s tick calls this, paused or not) */
    if(!g_nroot) return;
    if((g_seeking || g_spend || g_hold) && !g_sdown && !g_shdown && !g_npull && lv_tick_get() - g_gest_t >= 700){ g_seeking = 0; g_spend = 0; g_hold = 0; }   /* a tap on the ring leaves 'scrubbing' set after its release: the queue could not be pulled up again until the screen was rebuilt */
    if((g_sdown || g_shdown || g_npull) && lv_tick_get() - g_gest_t >= 700){
        g_sdown = g_shdown = 0; g_seeking = 0; g_spend = 0; g_hold = 0;
        if(g_npull && !(g_nbox && lv_anim_get(g_nbox, pull_exec))) pull_cleanup();
    }
}
/* the 1 s tick: nothing is rebuilt while a finger is down or a pull runs; the same song only updates the ring (glided), the times, the clock and the play icon */
/* pause <-> play on the big button. Plain button: the glyph picture changes. A theme's joined picture (a plain object, maybe in a layer stack, not an image): it is built again in the same place and order,
 * since a picture cannot be set on it. Either way the button after the swap is whichever the new state's art gives (the theme may draw only one of the two). */
static void np_play_swap(void){
    lv_obj_t *par = lv_obj_get_parent(g_nplic); int idx = (int)lv_obj_get_index(g_nplic);
    if(!g_nplsk && idx > 0){ lv_obj_t *cb = lv_obj_get_child(par, idx - 1); if(cb){ lv_obj_delete(cb); idx--; } }   /* the plain button's circle goes with its glyph */
    lv_obj_delete(g_nplic); g_nplic = NULL;
    cbtn(par, 189, 189, 122, OVC_, OVA_, D->playing ? "pause" : "play", 50, 215, 215, OVT_, act_toggle);
    g_nplic = lv_obj_get_child(par, -1); lv_obj_move_to_index(g_nplic, idx);
    g_nplsk = u2_sprite(D->playing ? "pause" : "play", S(122)) != NULL;
}
void u2_now_refresh(void){
    if(!g_nroot) return;
    if(g_sdown || g_shdown || g_npull){
        if(lv_tick_get() - g_gest_t < 700) return;   /* the finger is still feeding this gesture: leave it alone */
        /* no finger, yet a gesture flag is still set (its release went elsewhere, e.g. to an overlay): it is stale, and must not freeze this screen */
        g_sdown = g_shdown = 0; g_seeking = 0; g_spend = 0; g_hold = 0; if(g_npull) pull_cleanup();
    }
    if(!g_narc || D->now != g_nsong || D->now_ser != g_nser || cur_dark_cover() != g_ndark){ now_build(); return; }   /* (the buttons' glass is baked from the cover: it is redone when the cover's own colours arrive) */
    const u2_song *s = D->now >= 0 ? &D->songs[D->now] : NULL; if(!s) return;
    if(D->pos_s != g_pbase_s){ g_pbase_s = D->pos_s; g_ptp = lv_tick_get(); }   /* the ring runs on its own clock between these 1 Hz updates */
    nspin_update();
    if(g_hsup && !g_hold && lv_tick_elaps(g_gest_t) > 400) g_hsup = 0;   /* it only has to outlive the click that follows a hold's release; a press that lands off the ring never cleared it */
    /* the ring's colours are bound to the theme: they ease with everything else */
    if(lv_tick_get() < g_hold_until) goto skiplab;   /* just scrubbed: the times stay where the finger left them until the player catches up */
    if(g_nlA && g_nlB){ char a[12], b[12]; int left = s->dur_s - D->pos_s;
        snprintf(a, sizeof a, "%d:%02d", D->pos_s / 60, D->pos_s % 60); snprintf(b, sizeof b, "-%d:%02d", left / 60, left % 60);
        lv_label_set_text(g_nlA, a); lv_label_set_text(g_nlB, b); lv_obj_set_style_text_color(g_nlA, C(tow_(OVM_, .35f)), 0); lv_obj_set_style_text_color(g_nlB, C(OVM_), 0); }
    skiplab:;
    bat_sync();
    if(g_nplic && D->playing != g_nplaying){ pp_flash(D->playing); nspin_update(); int skin_now = g_nplsk || u2_sprite(D->playing ? "pause" : "play", S(122)) != NULL; if(skin_now) np_play_swap(); else { const lv_image_dsc_t *d = u2_icon(D->playing ? "pause" : "play", 50); if(d) lv_image_set_src(g_nplic, d); } g_nplaying = D->playing; if(!g_nhide){ pulse(g_nplic, 90); if(!g_nplsk){ lv_obj_t *cb = lv_obj_get_child(g_nroot, lv_obj_get_index(g_nplic) - 1); if(cb) pulse(cb, 45); } } }
}
void u2_now_create(lv_obj_t *root){
    g_nroot = root; lv_obj_clear_flag(root, LV_OBJ_FLAG_GESTURE_BUBBLE);
    lv_obj_add_event_cb(root, now_gesture_cb, LV_EVENT_GESTURE, NULL); g_nhide = 0; now_build();
}

/* ---- genre page: the genre's songs, tap = play ------------------------------------------------------------------ */
static int g_gnr = -1; static lv_obj_t *g_gnroot, *g_arroot;
void u2_genre_create(lv_obj_t *root, int g){
    g_gnr = g; g_gnroot = root;
    static int idx[400];
    root_bg(root, u2r()->bg); ground_fx_s(root, "genres");
    int n = (A && A->genre_songs && D && g >= 0 && g < D->n_genres) ? A->genre_songs(g, idx, 400) : 0;
    lv_obj_t *sc = scroller(root, 116, 384, LV_DIR_VER);
    for(int k = 0; k < n; k++){
        const u2_song *sg = &D->songs[idx[k]]; float y = k * 100 + 8;
        lv_obj_t *row = R_(sc, 0, y - 8, 500, 100, 0, 0, LV_OPA_TRANSP);
        ART_K(AK_SONG, row, sg->g, 47, 8, 78, 78, 5);
        T_(row, sg->title, 30, D->now == idx[k] ? 700 : 600, K_LIGHT, LV_OPA_COVER, 139, 15, 300, 36, LV_TEXT_ALIGN_LEFT);
        char sub[96]; sub_fit(sub, sizeof sub, sg->artist, sg->dur_s, 22, 500, 300);
        T_(row, sub, 22, 500, K_MUTE, LV_OPA_COVER, 139, 51, 300, 28, LV_TEXT_ALIGN_LEFT);
        hit(row, song_tap, (void *)(intptr_t)idx[k]); swipe_attach(row, SW_SONG, idx[k]);
    }
    if(n < 1) T_(sc, tr("No songs"), 26, 600, K_MUTE, LV_OPA_COVER, 50, 120, 400, 40, LV_TEXT_ALIGN_CENTER);
    R_(sc, 0, n * 100 + 110, 4, 4, 0, 0, LV_OPA_TRANSP);
    T_(root, (D && g >= 0 && g < D->n_genres) ? D->genres[g] : tr("Genre"), 28, 700, K_LIGHT, LV_OPA_COVER, 70, 74, 360, 34, LV_TEXT_ALIGN_CENTER);
    u2_island(root, 1);
    u2_mini(root);
}

/* ---- USB DAC: one big switch (the prototype's page); the stock source picker stays one tap away ----------------------- */
static lv_obj_t *g_uroot; static lv_obj_t *g_uring[2];
static void usb_ring_cb(void *o, int32_t v){   /* a ring grows out of the icon and fades: size + opacity only (no transform layers) */
    lv_obj_t *r = o; int d = S(150) + (S(60) * v) / 1000; lv_obj_set_size(r, d, d); lv_obj_set_pos(r, S(250) - d / 2, S(235) - d / 2);
    lv_obj_set_style_border_opa(r, (int)(160 * (1000 - v) / 1000), 0);
}
static void usb_tap(lv_event_t *e){ (void)e; if(A && A->usb_toggle) A->usb_toggle(); }
static void usb_modes_tap(lv_event_t *e){ (void)e; if(A && A->usb_modes) A->usb_modes(); }
static void usb_build(void){
    lv_obj_t *root = g_uroot; lv_obj_clean(root); plain(root);
    int on = A && A->usb_state ? A->usb_state() : 0;
    root_bg(root, u2r()->bg); ground_fx_s(root, "usb");
    stat_row(root);
    const lv_image_dsc_t *usp = u2_sprite(on ? "usbon" : "usboff", S(150));   /* a theme's joined DAC button (disc + icon, one picture) */
    if(usp){ lv_obj_t *im = skin_sprite(root, on ? "usbon" : "usboff", S(150), S(175), S(160)); lv_obj_add_flag(im, LV_OBJ_FLAG_CLICKABLE); hit(im, usb_tap, NULL); }
    else {
    lv_obj_t *c = R_(root, 175, 160, 150, 150, -1, K_PILL, LV_OPA_COVER); hit(c, usb_tap, NULL);
    IC_(root, on ? "usbgon" : "usbgoff", 108, 175.f, 160.f, on ? 0x3bd524 : K_MUTE); }   /* the glyph's picture is the disc's size (150 css = 108 px), so it goes exactly on the disc */
    for(int k = 0; k < 2; k++){
        lv_obj_t *r = lv_obj_create(root); lv_obj_remove_style_all(r); g_uring[k] = r;
        lv_obj_set_style_radius(r, LV_RADIUS_CIRCLE, 0); lv_obj_set_style_border_width(r, 2, 0);
        lv_obj_set_style_border_color(r, C(0x3bd524), 0); lv_obj_set_style_border_opa(r, 0, 0);
        lv_obj_remove_flag(r, LV_OBJ_FLAG_CLICKABLE); lv_obj_set_size(r, S(150), S(150)); lv_obj_set_pos(r, S(175), S(160));
        if(on){
            lv_anim_t a; lv_anim_init(&a); lv_anim_set_var(&a, r); lv_anim_set_exec_cb(&a, usb_ring_cb); lv_anim_set_values(&a, 0, 1000);
            lv_anim_set_duration(&a, 2400); lv_anim_set_delay(&a, k * 1200); lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
            lv_anim_set_path_cb(&a, lv_anim_path_ease_out); lv_anim_start(&a);
        }
    }
    T_(root, tr("USB DAC"), 34, 700, K_LIGHT, LV_OPA_COVER, 50, 98, 400, 42, LV_TEXT_ALIGN_CENTER);
    T_(root, on ? tr("Waiting for host") : tr("Tap to turn on"), 22, 500, K_MUTE, LV_OPA_COVER, 50, 340, 400, 28, LV_TEXT_ALIGN_CENTER);
    lv_obj_t *m = R_(root, 160, 408, 180, 44, 22, K_PILL, LV_OPA_COVER); skin_box(m, "usbchip");
    T_(root, tr("All sources"), 18, 600, K_PILLTX, LV_OPA_COVER, 160, 417, 180, 26, LV_TEXT_ALIGN_CENTER);
    hit(m, usb_modes_tap, NULL); lv_obj_set_ext_click_area(m, S(8));
}
void u2_usb_refresh(void){ if(g_uroot) usb_build(); }
void u2_usb_create(lv_obj_t *root){ g_uroot = root; usb_build(); }

/* ---- Settings (ours): a black page with diskOS settings, SSH, Battery, Power off, Restart -----------------------------------------------------
 * Battery keeps a day of history: the charge every 30 minutes from midnight (48 points) and, for each half hour, which programs used the CPU
 * (their share of the CPU time is the stand-in for their share of the drain: the player has no per-program power meter). */
#include <sys/reboot.h>
#include <sys/mount.h>
#include <errno.h>
#include <unistd.h>
#include <dirent.h>
#include <time.h>
#define BH_FILE "/usr/data/ui2_batt.hist"
#define BH_NP 6
typedef struct { char n[16]; uint32_t t; } bp_t;
static int g_bh[48], g_bh_day = -1, g_bh_slot = -1; static bp_t g_bp[48][BH_NP]; static bp_t g_bacc[24]; static int g_bnacc;
static lv_obj_t *g_sroot; static int g_spage, g_bmode, g_bsel = -1;
extern void u2_mirror_save(const char *path); extern void u2_mirror_restore(const char *path);
static void bh_save(void){
    char tmp[64]; snprintf(tmp, sizeof tmp, "%s.tmp", BH_FILE); FILE *f = fopen(tmp, "w"); if(!f) return;
    fprintf(f, "%d\n", g_bh_day); for(int i = 0; i < 48; i++){ fprintf(f, "S %d %d\n", i, g_bh[i]); for(int k = 0; k < BH_NP; k++) if(g_bp[i][k].t) fprintf(f, "P %d %s %u\n", i, g_bp[i][k].n, g_bp[i][k].t); }
    fclose(f); rename(tmp, BH_FILE); u2_mirror_save(BH_FILE);
}
static void bh_reset(int day){ g_bh_day = day; for(int i = 0; i < 48; i++) g_bh[i] = -1; memset(g_bp, 0, sizeof g_bp); g_bnacc = 0; memset(g_bacc, 0, sizeof g_bacc); }
static void bh_load(int day){
    bh_reset(day); u2_mirror_restore(BH_FILE); FILE *f = fopen(BH_FILE, "r"); if(!f) return; char ln[96]; int d = -1; if(fgets(ln, sizeof ln, f)) d = atoi(ln);
    if(d != day){ fclose(f); return; }
    while(fgets(ln, sizeof ln, f)){ int i, v; char nm[40]; unsigned t;
        if(sscanf(ln, "S %d %d", &i, &v) == 2 && i >= 0 && i < 48) g_bh[i] = v;
        else if(sscanf(ln, "P %d %15s %u", &i, nm, &t) == 3 && i >= 0 && i < 48){ for(int k = 0; k < BH_NP; k++) if(!g_bp[i][k].t){ snprintf(g_bp[i][k].n, sizeof g_bp[i][k].n, "%s", nm); g_bp[i][k].t = t; break; } } }
    fclose(f);
}
static void bh_acc_add(const char *nm, uint32_t t){ if(!t) return; for(int i = 0; i < g_bnacc; i++) if(!strcmp(g_bacc[i].n, nm)){ g_bacc[i].t += t; return; } if(g_bnacc < 24){ snprintf(g_bacc[g_bnacc].n, sizeof g_bacc[0].n, "%s", nm); g_bacc[g_bnacc++].t = t; } }
static void bh_sample_cpu(void){   /* one look at /proc: what each program used since the last look */
    static struct { int pid; uint32_t t; } prev[160]; static int np; struct { int pid; uint32_t t; } cur[160]; int nc = 0;
    DIR *d = opendir("/proc"); if(!d) return; struct dirent *e;
    while((e = readdir(d)) && nc < 160){ int pid = atoi(e->d_name); if(pid <= 0) continue; char p[48], b[400]; snprintf(p, sizeof p, "/proc/%d/stat", pid); FILE *f = fopen(p, "r"); if(!f) continue;
        size_t n = fread(b, 1, sizeof b - 1, f); fclose(f); b[n] = 0; char *a = strchr(b, '('), *z = strrchr(b, ')'); if(!a || !z) continue; *z = 0; char nm[16]; snprintf(nm, sizeof nm, "%s", a + 1);
        unsigned long ut = 0, st = 0; if(sscanf(z + 2, "%*c %*d %*d %*d %*d %*d %*u %*u %*u %*u %*u %lu %lu", &ut, &st) != 2) continue;
        uint32_t t = (uint32_t)(ut + st); cur[nc].pid = pid; cur[nc].t = t; nc++;
        for(int i = 0; i < np; i++) if(prev[i].pid == pid){ if(t > prev[i].t) bh_acc_add(nm, t - prev[i].t); break; } }
    closedir(d); memcpy(prev, cur, sizeof(cur[0]) * nc); np = nc;
}
extern int ui_screen_backlight_on(void);
static int rd_str_is(const char *path, const char *want){ char b[24] = ""; FILE *f = fopen(path, "r"); if(!f) return 0; if(fgets(b, sizeof b, f)){} fclose(f); return !strncmp(b, want, strlen(want)); }
static void bh_sample_hw(void){   /* what is not a program but still drains the battery, in the same unit as a program's CPU time (1 tick = 10 ms of one core at full speed);
                                   * weights follow the usual phone power-profile ratios: a lit OLED ~ 0.4 of a busy core, the Wi-Fi radio ~ 0.5, Bluetooth ~ 0.12, a USB DAC feeding ~ 0.2 */
    static uint32_t last; uint32_t now = lv_tick_get(); if(!last){ last = now; return; } uint32_t ms = now - last; last = now; if(ms > 300000) return;
    uint32_t tk = ms / 10;   /* ticks the interval holds for one core */
    if(ui_screen_backlight_on()) bh_acc_add("Screen", tk * 40 / 100);
    if(rd_str_is("/sys/class/net/wlan0/operstate", "up")) bh_acc_add("Wi-Fi", tk * 50 / 100);
    if(rd_str_is("/sys/class/bluetooth/hci0/power/runtime_status", "active")) bh_acc_add("Bluetooth", tk * 12 / 100);
}
static void bh_close_slot(int slot){   /* the half hour is over: keep its biggest six programs */
    if(slot < 0 || slot >= 48) return; for(int a = 0; a < g_bnacc; a++) for(int b = a + 1; b < g_bnacc; b++) if(g_bacc[b].t > g_bacc[a].t){ bp_t x = g_bacc[a]; g_bacc[a] = g_bacc[b]; g_bacc[b] = x; }
    memset(g_bp[slot], 0, sizeof g_bp[slot]); for(int k = 0; k < BH_NP && k < g_bnacc; k++) g_bp[slot][k] = g_bacc[k]; g_bnacc = 0; memset(g_bacc, 0, sizeof g_bacc);
}
static void bh_tick(lv_timer_t *t){
    (void)t; if(!D) return; time_t tt = time(NULL); struct tm tm; localtime_r(&tt, &tm); int day = tm.tm_year * 400 + tm.tm_yday, slot = (tm.tm_hour * 60 + tm.tm_min) / 30;
    if(g_bh_day < 0) bh_load(day);
    if(day != g_bh_day){ bh_reset(day); g_bh_slot = -1; }
    bh_sample_cpu(); bh_sample_hw();
    if(slot != g_bh_slot){ if(g_bh_slot >= 0 && g_bh_slot < slot) bh_close_slot(g_bh_slot); g_bh_slot = slot; if(D->batt >= 0) g_bh[slot] = D->batt; bh_save(); }
    else if(D->batt >= 0) g_bh[slot] = D->batt;
}
static void set_build(void); static lv_obj_t *g_setsc; static int g_set_sy; static lv_obj_t *g_setdots[12]; static int g_setdn; static void set_dots_upd(lv_event_t *e);
static void set_so_pick(lv_event_t *e){ int i = (int)(intptr_t)lv_event_get_user_data(e); if(i >= 0 && i < 5) (void)cfg_set_int("screenoff_idx", i); set_build(); }
extern int cfg_get_int(const char *key, int def); extern int cfg_set_int(const char *key, int v);
int u2_fixhdr(void){ return cfg_get_int("flac_repair", 0); }   /* the same switch as Library > Maintenance > Repair FLAC Files: off by default */
static void set_fixhdr(lv_event_t *e){ (void)e; (void)cfg_set_int("flac_repair", u2_fixhdr() ? 0 : 1); set_build(); }
static void set_goto(lv_event_t *e){ if(g_spage == 0 && g_setsc && lv_obj_is_valid(g_setsc)) g_set_sy = (int)lv_obj_get_scroll_y(g_setsc); g_spage = (int)(intptr_t)lv_event_get_user_data(e); g_bsel = -1; set_build(); }
static void set_disk(lv_event_t *e){ (void)e; screen_show(SCR_SETTINGS); }
static void set_ssh(lv_event_t *e){ (void)e; debug_open(); }
static void pw_go_tick(lv_timer_t *t){ int off = (int)(intptr_t)lv_timer_get_user_data(t); lv_timer_delete(t); sync(); if(off){ reboot(RB_POWER_OFF); (void)!system("poweroff"); } else { reboot(RB_AUTOBOOT); (void)!system("reboot"); } }
static void pw_yes(lv_event_t *e){ int off = (int)(intptr_t)lv_event_get_user_data(e); lv_timer_t *tm = lv_timer_create(pw_go_tick, 700, (void *)(intptr_t)off); lv_timer_set_repeat_count(tm, 1); }
static lv_obj_t *g_sconf; static lv_timer_t *g_sconf_tm;
static void set_conf_close(void){ if(g_sconf_tm){ lv_timer_delete(g_sconf_tm); g_sconf_tm = NULL; } if(g_sconf && lv_obj_is_valid(g_sconf)) lv_obj_delete(g_sconf); g_sconf = NULL; }
static void set_conf_no(lv_event_t *e){ (void)e; set_conf_close(); }
static void set_conf_to(lv_timer_t *t){ (void)t; g_sconf_tm = NULL; set_conf_close(); }   /* left alone (or the player slept): it goes away by itself */
static void set_confirm(lv_event_t *e){
    int off = (int)(intptr_t)lv_event_get_user_data(e); set_conf_close(); lv_obj_t *v = R_(g_sroot, 0, 0, 500, 500, 0, 0x000000, 235); g_sconf = v; lv_obj_add_flag(v, LV_OBJ_FLAG_CLICKABLE);   /* part of this screen, not a layer above everything: it can never outlive it */
    T_(v, off ? tr("Power off?") : tr("Restart?"), 34, 700, 0xffffff, LV_OPA_COVER, 50, 140, 400, 44, LV_TEXT_ALIGN_CENTER);
    T_(v, off ? tr("The player shuts down.") : tr("The whole player restarts."), 22, 500, 0xa0a0a0, LV_OPA_COVER, 50, 196, 400, 30, LV_TEXT_ALIGN_CENTER);
    lv_obj_t *y = R_(v, 120, 262, 260, 60, 30, 0xff5a4f, LV_OPA_COVER); T_(y, off ? tr("Power off") : tr("Restart"), 24, 700, 0x000000, LV_OPA_COVER, 0, 0, 260, 60, LV_TEXT_ALIGN_CENTER); hit(y, pw_yes, (void *)(intptr_t)off);
    lv_obj_t *n = R_(v, 120, 336, 260, 60, 30, 0x2a2a2a, LV_OPA_COVER); T_(n, tr("Cancel"), 24, 700, 0xffffff, LV_OPA_COVER, 0, 0, 260, 60, LV_TEXT_ALIGN_CENTER); hit(n, set_conf_no, NULL);
    g_sconf_tm = lv_timer_create(set_conf_to, 12000, NULL); lv_timer_set_repeat_count(g_sconf_tm, 1);
}
static lv_obj_t *set_pill(lv_obj_t *root, int y, const char *txt, lv_event_cb_t cb, void *ud, uint32_t bg, uint32_t fg){
    lv_obj_t *b = R_(root, 85, y, 330, 54, 12, bg, LV_OPA_COVER); T_(b, txt, 22, 650, fg, LV_OPA_COVER, 22, 0, 290, 54, LV_TEXT_ALIGN_LEFT); hit(b, cb, ud); lv_obj_set_ext_click_area(b, S(4)); return b;
}
static lv_obj_t *g_bcur, *g_bbox; static int g_bgx = 60, g_bgw = 380;
static lv_obj_t *g_bhd, *g_bno, *g_bl[3], *g_bbg[3], *g_bfl[3], *g_bbar[48]; static int g_bsw = -1, g_bbh[48];
static void bat_swell(int i){   /* the bar the line is on grows a little and brightens; the one it left goes back */
    if(g_bsw == i) return;
    if(g_bsw >= 0 && g_bbar[g_bsw] && lv_obj_is_valid(g_bbar[g_bsw])){ lv_obj_t *o = g_bbar[g_bsw]; int h = g_bbh[g_bsw]; lv_obj_set_style_bg_color(o, C(0x5fd47a), 0); lv_obj_set_size(o, S(6), S(h)); lv_obj_set_pos(o, S(g_bgx + 4 + (g_bgw - 8) * g_bsw / 48.f), S(168 + 140 - 6 - h)); }
    g_bsw = i;
    if(i >= 0 && g_bbar[i] && lv_obj_is_valid(g_bbar[i])){ lv_obj_t *o = g_bbar[i]; int h = g_bbh[i]; lv_obj_set_style_bg_color(o, C(0x9af5b0), 0); lv_obj_set_size(o, S(10), S(h)); lv_obj_set_pos(o, S(g_bgx + 4 + (g_bgw - 8) * i / 48.f - 2), S(168 + 140 - 6 - h)); lv_obj_move_foreground(o); if(g_bcur && lv_obj_is_valid(g_bcur)) lv_obj_move_foreground(g_bcur); }
}
static void bat_fill_box(void){   /* what sits under the graph for the bar the cursor is on: the widgets stay, only their text and widths change (no rebuild while the finger moves) */
    if(!g_bhd || !lv_obj_is_valid(g_bhd) || g_bsel < 0) return;
    char h[48]; if(g_bh[g_bsel] >= 0) snprintf(h, sizeof h, "%d:%02d   %d%%", g_bsel / 2, (g_bsel % 2) * 30, g_bh[g_bsel]); else snprintf(h, sizeof h, "%d:%02d   -", g_bsel / 2, (g_bsel % 2) * 30);
    lv_label_set_text(g_bhd, h);
    uint32_t tot = 0; for(int k = 0; k < BH_NP; k++) tot += g_bp[g_bsel][k].t;
    if(!tot) lv_obj_remove_flag(g_bno, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(g_bno, LV_OBJ_FLAG_HIDDEN);
    for(int k = 0; k < 3; k++){ int on = tot && g_bp[g_bsel][k].t;
        if(!on){ lv_obj_add_flag(g_bl[k], LV_OBJ_FLAG_HIDDEN); lv_obj_add_flag(g_bbg[k], LV_OBJ_FLAG_HIDDEN); lv_obj_add_flag(g_bfl[k], LV_OBJ_FLAG_HIDDEN); continue; }
        int pc = (int)(100u * g_bp[g_bsel][k].t / tot); char l[40]; snprintf(l, sizeof l, "%d%%  %s", pc, g_bp[g_bsel][k].n); lv_label_set_text(g_bl[k], l);
        lv_obj_set_width(g_bfl[k], S(2 * pc > 0 ? 2 * pc : 2)); lv_obj_remove_flag(g_bl[k], LV_OBJ_FLAG_HIDDEN); lv_obj_remove_flag(g_bbg[k], LV_OBJ_FLAG_HIDDEN); lv_obj_remove_flag(g_bfl[k], LV_OBJ_FLAG_HIDDEN); }
}
static void bat_cursor(lv_event_t *e){   /* a finger in the graph drags a thin line; the bar it ends on counts as tapped */
    lv_event_code_t c = lv_event_get_code(e); if(g_bmode != 1) return; lv_indev_t *in = lv_indev_active(); if(!in) return; lv_point_t p; lv_indev_get_point(in, &p);
    if(c != LV_EVENT_PRESSED && c != LV_EVENT_PRESSING && c != LV_EVENT_RELEASED) return;
    static int edge; if(c == LV_EVENT_PRESSED) edge = p.x < S(40); if(edge) return;   /* a back swipe from the left edge does not move the line */
    float cx = p.x / 0.72f; int i = (int)((cx - g_bgx - 4) / (g_bgw - 8) * 48.f); if(i < 0) i = 0; if(i > 47) i = 47;
    if(g_bcur && lv_obj_is_valid(g_bcur)){ lv_obj_remove_flag(g_bcur, LV_OBJ_FLAG_HIDDEN); lv_obj_set_x(g_bcur, S(g_bgx + 4 + (g_bgw - 8) * (cx < g_bgx + 4 ? 0.f : cx > g_bgx + g_bgw - 4 ? 48.f : (cx - g_bgx - 4) / (g_bgw - 8) * 48.f) / 48.f - 1)); }   /* the line follows the finger itself; the bar under it is the one that swells */
    if(i != g_bsel){ g_bsel = i; bat_swell(i); bat_fill_box(); }
}
static void bat_mode(lv_event_t *e){ (void)e; g_bmode = !g_bmode; g_bsel = -1; g_bsw = -1; set_build(); }
static void bat_page(lv_obj_t *root){
    time_t tt = time(NULL); struct tm tm; localtime_r(&tt, &tm); int cs = (tm.tm_hour * 60 + tm.tm_min) / 30; if(D && g_bh_slot == cs && D->batt >= 0) g_bh[cs] = D->batt;
    const int gx = 60, gy = 168, gw = 380, gh = 140; g_bgx = gx; g_bgw = gw;
    char b[40]; snprintf(b, sizeof b, "%d%%", D && D->batt >= 0 ? D->batt : 0); T_(root, b, 36, 700, 0xffffff, LV_OPA_COVER, gx, 108, 200, 44, LV_TEXT_ALIGN_LEFT);
    R_(root, gx, gy, gw, gh, 10, 0x101010, LV_OPA_COVER);
    for(int q = 1; q < 4; q++){ int ly = gy + gh * q / 4; R_(root, gx, ly, gw, 1, 0, 0x2a2a2a, LV_OPA_COVER); char pl[8]; snprintf(pl, sizeof pl, "%d%%", 100 - 25 * q); T_(root, pl, 14, 600, 0x808080, LV_OPA_COVER, gx + 4, ly - 15, 44, 16, LV_TEXT_ALIGN_LEFT); }
    if(g_bmode == 0){
        static lv_point_precise_t pts[48]; int n = 0; for(int i = 0; i < 48; i++) if(g_bh[i] >= 0){ pts[n].x = S(gx + 4 + (gw - 8) * i / 47.f); pts[n].y = S(gy + gh - 6 - (gh - 12) * g_bh[i] / 100.f); n++; }
        if(n >= 2){ lv_obj_t *ln = lv_line_create(root); lv_obj_remove_flag(ln, LV_OBJ_FLAG_CLICKABLE); lv_obj_set_pos(ln, 0, 0); lv_obj_set_style_line_width(ln, S(3), 0); lv_obj_set_style_line_color(ln, C(0x5fd47a), 0); lv_obj_set_style_line_rounded(ln, true, 0); lv_line_set_points(ln, pts, n); }
        else T_(root, tr("Collecting the day..."), 20, 500, 0x808080, LV_OPA_COVER, gx, gy + 56, gw, 28, LV_TEXT_ALIGN_CENTER);
    } else {
        memset(g_bbar, 0, sizeof g_bbar); for(int i = 0; i < 48; i++){ if(g_bh[i] < 0) continue; int h = (gh - 12) * g_bh[i] / 100; if(h < 2) h = 2; g_bbh[i] = h; g_bbar[i] = R_(root, gx + 4 + (gw - 8) * i / 48.f, gy + gh - 6 - h, 6, h, 2, 0x5fd47a, LV_OPA_COVER); }
        g_bcur = R_(root, gx, gy, 2, gh, 1, 0xffffff, LV_OPA_COVER); lv_obj_remove_flag(g_bcur, LV_OBJ_FLAG_CLICKABLE); lv_obj_add_flag(g_bcur, LV_OBJ_FLAG_HIDDEN);
        lv_obj_t *z = R_(root, gx - 10, gy - 10, gw + 20, gh + 20, 0, 0, LV_OPA_TRANSP); lv_obj_add_flag(z, LV_OBJ_FLAG_CLICKABLE); lv_obj_add_event_cb(z, bat_cursor, LV_EVENT_ALL, NULL);
        g_bbox = lv_obj_create(root); lv_obj_remove_style_all(g_bbox); lv_obj_remove_flag(g_bbox, LV_OBJ_FLAG_CLICKABLE); lv_obj_set_pos(g_bbox, S(100), S(366)); lv_obj_set_size(g_bbox, S(300), S(100));
        g_bhd = T_(g_bbox, "", 18, 650, 0xffffff, LV_OPA_COVER, 0, 0, 300, 24, LV_TEXT_ALIGN_CENTER); g_bno = T_(g_bbox, tr("No program data for this half hour"), 15, 500, 0x808080, LV_OPA_COVER, 0, 28, 300, 20, LV_TEXT_ALIGN_CENTER);
        for(int k = 0; k < 3; k++){ int y = 28 + k * 22; g_bbg[k] = R_(g_bbox, 50, y + 17, 200, 3, 1, 0x2a2a2a, LV_OPA_COVER); g_bfl[k] = R_(g_bbox, 50, y + 17, 2, 3, 1, 0x5fd47a, LV_OPA_COVER); g_bl[k] = T_(g_bbox, "", 14, 600, 0xd0d0d0, LV_OPA_COVER, 50, y - 1, 200, 18, LV_TEXT_ALIGN_LEFT); lv_obj_add_flag(g_bbg[k], LV_OBJ_FLAG_HIDDEN); lv_obj_add_flag(g_bfl[k], LV_OBJ_FLAG_HIDDEN); lv_obj_add_flag(g_bl[k], LV_OBJ_FLAG_HIDDEN); }
        lv_obj_add_flag(g_bno, LV_OBJ_FLAG_HIDDEN);
    }
    T_(root, "0:00", 14, 600, 0x808080, LV_OPA_COVER, gx, gy + gh + 4, 60, 18, LV_TEXT_ALIGN_LEFT); T_(root, "12:00", 14, 600, 0x808080, LV_OPA_COVER, gx + gw / 2 - 30, gy + gh + 4, 60, 18, LV_TEXT_ALIGN_CENTER); T_(root, "24:00", 14, 600, 0x808080, LV_OPA_COVER, gx + gw - 60, gy + gh + 4, 60, 18, LV_TEXT_ALIGN_RIGHT);
    lv_obj_t *m = R_(root, 195, 330, 110, 32, 16, 0x2a2a2a, LV_OPA_COVER); T_(m, g_bmode ? tr("Line") : tr("Bars"), 17, 650, 0xffffff, LV_OPA_COVER, 0, 0, 110, 32, LV_TEXT_ALIGN_CENTER); hit(m, bat_mode, NULL);
}
static void set_radios(lv_event_t *e);
static void set_sv_pick(lv_event_t *e){ int i = (int)(intptr_t)lv_event_get_user_data(e); if(i >= 0 && i < 3) (void)cfg_set_int("ui2_saver", i); set_build(); }
static void set_radios(lv_event_t *e){ (void)e; (void)cfg_set_int("ui2_radios_page", !cfg_get_int("ui2_radios_page", 0)); set_build(); }
static const int AO_SECS[5] = { 30, 120, 300, 600, 0 };   /* Auto shutdown choices: 30 s, 2, 5, 10 min, never */
int u2_autooff_secs(int stock){   /* what the player's idle power-off timer uses: the Auto shutdown choice (else the stock one), at most 30 s while the battery saver is on */
    int v = cfg_get_int("ui2_autooff_s", -1), s = v < 0 ? stock : v;
    if(u2_saver() && (s <= 0 || s > 30)) s = 30;
    return s;
}
static void set_ao_pick(lv_event_t *e){ int i = (int)(intptr_t)lv_event_get_user_data(e); if(i >= 0 && i < 5) (void)cfg_set_int("ui2_autooff_s", AO_SECS[i]); set_build(); }
int u2_inv_dark(void){ return cur_dark_cover() && cfg_get_int("ui2_invdark", 1); }
static void set_invdark(lv_event_t *e){ (void)e; (void)cfg_set_int("ui2_invdark", !cfg_get_int("ui2_invdark", 1)); set_build(); }
static void set_hints(lv_event_t *e){ (void)e; u2_hints_set(!u2_hints_on()); set_build(); }
static void set_eject(lv_event_t *e){   /* like ejecting a drive on a PC: finish every write, pause, let go of the card; only then is it safe to pull */
    (void)e; sync(); if(D && D->playing && A && A->toggle) A->toggle();
    int ok = umount2("/tmp/sdcard", 0) == 0; if(!ok && errno == EBUSY) ok = umount2("/tmp/sdcard", MNT_DETACH) == 0;
    if(ok) u2_toast(tr("Card ejected, safe to remove")); else u2_toast_err(errno == EBUSY ? ERR_EJECT_BUSY : ERR_EJECT, tr("Could not eject the card"));
}
static lv_obj_t *set_row(lv_obj_t *p, int y, const char *txt, lv_event_cb_t cb, void *ud, uint32_t bg, uint32_t fg){
    lv_obj_t *b = R_(p, 85, y, 330, 54, 12, bg, LV_OPA_COVER); T_(b, txt, 22, 650, fg, LV_OPA_COVER, 22, 0, 290, 54, LV_TEXT_ALIGN_LEFT); hit(b, cb, ud); lv_obj_set_ext_click_area(b, S(4)); return b;
}
static void set_switch_row(lv_obj_t *p, int y, const char *txt, int on, lv_event_cb_t cb){
    lv_obj_t *b = R_(p, 85, y, 330, 54, 12, 0x0e0e0e, LV_OPA_COVER); T_(b, txt, 21, 650, 0xffffff, LV_OPA_COVER, 22, 0, 215, 54, LV_TEXT_ALIGN_LEFT);
    lv_obj_t *sw = R_(b, 246, 10, 68, 34, 17, on ? 0x5fd47a : 0x3a3a3a, LV_OPA_COVER); R_(sw, on ? 36 : 3, 3, 28, 28, 14, 0xffffff, LV_OPA_COVER); hit(b, cb, NULL); lv_obj_set_ext_click_area(b, S(5));
}
static void set_build(void){
    lv_obj_t *root = g_sroot; if(!root) return; if(g_spage == 0 && g_setsc && lv_obj_is_valid(g_setsc)) g_set_sy = (int)lv_obj_get_scroll_y(g_setsc); g_setsc = NULL; if(g_sconf_tm){ lv_timer_delete(g_sconf_tm); g_sconf_tm = NULL; } g_sconf = NULL; lv_obj_clean(root); plain(root); root_bg(root, 0x000000); stat_row(root);
    if(g_spage == 1){ T_(root, tr("Battery"), 20, 650, 0x808080, LV_OPA_COVER, 50, 80, 400, 26, LV_TEXT_ALIGN_CENTER); bat_page(root); return; }
    if(g_spage == 4){
        T_(root, tr("Battery"), 22, 650, 0x808080, LV_OPA_COVER, 50, 80, 400, 30, LV_TEXT_ALIGN_CENTER);
        char bt[40]; snprintf(bt, sizeof bt, "%d%%%s", D && D->batt >= 0 ? D->batt : 0, D && D->charging ? "  charging" : ""); T_(root, bt, 34, 700, 0xffffff, LV_OPA_COVER, 50, 112, 400, 42, LV_TEXT_ALIGN_CENTER);
        lv_obj_t *sc = scroller(root, 160, 300, LV_DIR_VER);   /* more rows than the lower part of the round screen holds: they scroll */
        T_(sc, tr("Battery saver"), 17, 650, 0x808080, LV_OPA_COVER, 85, 4, 330, 22, LV_TEXT_ALIGN_LEFT);
        static const char *const N[3] = { "Off", "Auto (at 20%)", "On" };
        int cur = cfg_get_int("ui2_saver", 1);
        for(int i = 0; i < 3; i++){ int sel = cur == i; lv_obj_t *b = set_row(sc, 30 + i * 58, tr(N[i]), set_sv_pick, (void *)(intptr_t)i, sel ? 0x122015 : 0x0e0e0e, 0xffffff);
            if(sel) R_(b, 290, 19, 16, 16, 8, 0x5fd47a, LV_OPA_COVER); }
        set_switch_row(sc, 30 + 3 * 58 + 8, tr("Radios on their page"), cfg_get_int("ui2_radios_page", 0), set_radios);
        set_row(sc, 30 + 4 * 58 + 16, tr("Battery Usage"), set_goto, (void *)1, 0x0e0e0e, 0xffffff);
        R_(sc, 0, 30 + 5 * 58 + 80, 10, 10, 0, 0, LV_OPA_TRANSP);
        return;
    }
    if(g_spage == 3){
        T_(root, tr("Screen off"), 22, 650, 0x808080, LV_OPA_COVER, 50, 80, 400, 30, LV_TEXT_ALIGN_CENTER);
        static const char *const N[5] = { "Off", "30 seconds", "1 minute", "2 minutes", "5 minutes" };
        int cur = cfg_get_int("screenoff_idx", 3);
        for(int i = 0; i < 5; i++){ int sel = cur == i; lv_obj_t *b = set_row(root, 120 + i * 62, tr(N[i]), set_so_pick, (void *)(intptr_t)i, sel ? 0x122015 : 0x0e0e0e, 0xffffff);
            if(sel) R_(b, 290, 19, 16, 16, 8, 0x5fd47a, LV_OPA_COVER); }
        return;
    }
    if(g_spage == 2){
        T_(root, tr("Auto shutdown"), 22, 650, 0x808080, LV_OPA_COVER, 50, 80, 400, 30, LV_TEXT_ALIGN_CENTER);
        static const char *const N[5] = { "30 seconds", "2 minutes", "5 minutes", "10 minutes", "Never" };
        int cur = cfg_get_int("ui2_autooff_s", -1);
        for(int i = 0; i < 5; i++){ int sel = cur >= 0 ? cur == AO_SECS[i] : i == 4; lv_obj_t *b = set_row(root, 120 + i * 62, tr(N[i]), set_ao_pick, (void *)(intptr_t)i, sel ? 0x122015 : 0x0e0e0e, 0xffffff);
            if(sel) R_(b, 290, 19, 16, 16, 8, 0x5fd47a, LV_OPA_COVER); }
        return;
    }
    g_nogsb = 1; lv_obj_t *sc = scroller(root, 70, 380, LV_DIR_VER); g_nogsb = 0; g_setsc = sc;   /* the rows scroll: there are more of them than the screen holds */
    int y = 14;
    set_row(sc, y, "diskOS settings", set_disk, NULL, 0x0e0e0e, 0xffffff); y += 62;
    set_row(sc, y, "SSH", set_ssh, NULL, 0x0e0e0e, 0xffffff); y += 62;
    set_row(sc, y, tr("Battery"), set_goto, (void *)4, 0x0e0e0e, 0xffffff); y += 62;
    { int v = cfg_get_int("ui2_autooff_s", -1); char t[40]; const char *lab = "Auto shutdown";
      lv_obj_t *b = set_row(sc, y, tr(lab), set_goto, (void *)2, 0x0e0e0e, 0xffffff); (void)t; (void)v; (void)b; y += 62; }
    set_row(sc, y, tr("Screen off"), set_goto, (void *)3, 0x0e0e0e, 0xffffff); y += 62;
    set_row(sc, y, tr("Eject SD card"), set_eject, NULL, 0x0e0e0e, 0xffffff); y += 62;
    set_switch_row(sc, y, tr("Repair file headers"), u2_fixhdr(), set_fixhdr); y += 62;   /* off by default: when on, a song file with no usable header may be rewritten on the card */
    set_switch_row(sc, y, tr("Invert on dark covers"), cfg_get_int("ui2_invdark", 1), set_invdark); y += 62;
    set_switch_row(sc, y, tr("Hints"), u2_hints_on(), set_hints); y += 62;
    set_row(sc, y, tr("Power off"), set_confirm, (void *)1, 0x1d0b09, 0xff7a6f); y += 62;
    set_row(sc, y, tr("Restart"), set_confirm, (void *)0, 0x1d0b09, 0xff7a6f); y += 62;
    R_(sc, 0, y, 10, 40, 0, 0, LV_OPA_TRANSP);   /* room under the last row */
    { int nd = (y - 14) / 62; if(nd > 12) nd = 12; if(nd < 2) nd = 2;   /* one dot per row, down the right rim like the menu's: the one in the accent is where you are */
      static lv_obj_t *dots[12]; g_nobind = 1;
      for(int i = 0; i < nd; i++){ float dy = (i - (nd - 1) / 2.f) * 17.f, x = 250.f + sqrtf(236.f * 236.f - dy * dy) - 4.5f + 2.f; dots[i] = R_(root, x, 250.f + dy - 4.5f, 9, 9, -1, u2r()->line, LV_OPA_COVER); lv_obj_remove_flag(dots[i], LV_OBJ_FLAG_CLICKABLE); }
      g_nobind = 0; g_setdn = nd; memcpy(g_setdots, dots, sizeof(lv_obj_t *) * nd);
      lv_obj_add_event_cb(sc, set_dots_upd, LV_EVENT_SCROLL, NULL); set_dots_upd(NULL); }
    lv_obj_update_layout(sc); lv_obj_scroll_to_y(sc, g_set_sy, LV_ANIM_OFF);   /* a tap on a row leaves the page where it was */
}
void u2_set_refresh(void){ if(g_sroot){ g_spage = 0; g_set_sy = 0; set_build(); } }
static void set_dots_upd(lv_event_t *e){
    (void)e; if(!g_setsc || !lv_obj_is_valid(g_setsc) || g_setdn < 2) return;
    int mx = lv_obj_get_scroll_bottom(g_setsc) + lv_obj_get_scroll_y(g_setsc); if(mx < 1) mx = 1;
    int cur = (int)lrintf((float)lv_obj_get_scroll_y(g_setsc) / mx * (g_setdn - 1)); if(cur < 0) cur = 0; if(cur >= g_setdn) cur = g_setdn - 1;
    for(int i = 0; i < g_setdn; i++) if(g_setdots[i] && lv_obj_is_valid(g_setdots[i])) skin_dot(g_setdots[i], i == cur, u2r()->a1, u2r()->line);
}
void u2_set_create(lv_obj_t *root){ g_sroot = root; set_build(); lv_timer_create(bh_tick, 60000, NULL); bh_tick(NULL); }

/* ---- Themes: a honeycomb of bubbles (or a list). Drag to browse; tap the middle bubble to set that theme: the whole UI changes and a "Keep these changes?"
 * card counts down 5 s, then the theme goes back by itself unless you press Keep. Touch and hold = Grid / List view. Cell 0 is "Default", cell n is theme n-1. --- */
#define HBN (U2T_MAX + 2)   /* +1: the grid's own switch bubble is one more cell, after the last theme */
#define HB_HERO 132.f   /* css px: the bubble in the middle */
#define HB_SP 126.f     /* css px: distance between neighbouring bubble centres */
#define U2T_VIEW "/usr/data/ui2_themes.view"
#define U2T_SEEN "/usr/data/ui2_themes.seen"   /* the themes you have already looked at: anything else is a new find */
typedef struct { lv_obj_t *disc, *inner, *dot, *img; } hb_t;
/* the glow behind the picked bubble: ONE soft white radial falloff, built once as an 8-bit alpha picture with noise added before rounding (dither), so no rings or bands show */
#define GLOW_N 160
static uint8_t g_gbuf[GLOW_N * GLOW_N]; static lv_image_dsc_t g_gdsc; static int g_gok;
static const lv_image_dsc_t *glow_img(void){
    if(!g_gok){ g_gok = 1; uint32_t h = 2463534242u;
        for(int y = 0; y < GLOW_N; y++) for(int x = 0; x < GLOW_N; x++){
            float dx = (x + .5f) / (GLOW_N / 2) - 1.f, dy = (y + .5f) / (GLOW_N / 2) - 1.f, r = sqrtf(dx * dx + dy * dy), t = (1.f - r) / (1.f - .70f);   /* full at the bubble's edge, nothing at the rim */
            t = t < 0 ? 0 : t > 1 ? 1 : t; float a = t * t * (3.f - 2.f * t); a *= a * 105.f;   /* soft shoulder, gentle tail */
            h ^= h << 13; h ^= h >> 17; h ^= h << 5; float n = ((h & 0xffff) / 65535.f) - .5f + (((h >> 16) & 0xffff) / 65535.f) - .5f;   /* triangular noise */
            float v = a + n; g_gbuf[y * GLOW_N + x] = (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v + .5f); }
        memset(&g_gdsc, 0, sizeof g_gdsc); g_gdsc.header.magic = LV_IMAGE_HEADER_MAGIC; g_gdsc.header.cf = LV_COLOR_FORMAT_A8; g_gdsc.header.w = GLOW_N; g_gdsc.header.h = GLOW_N; g_gdsc.header.stride = GLOW_N; g_gdsc.data = g_gbuf; g_gdsc.data_size = sizeof g_gbuf; }
    return &g_gdsc;
}
static lv_obj_t *g_hscrim, *g_hglow[3], *g_hpill, *g_hpilll, *g_hlsc, *g_hrow[HBN], *g_hrn[HBN], *g_hrs[HBN], *g_htop; static void *g_hgsb; static int g_hpick = -1, g_hpunch; static lv_obj_t *g_throot, *g_hlay, *g_hname, *g_hsub; static u2_theme_t g_tl[U2T_MAX]; static int g_tn;
static int g_hglf = -9; static hb_t g_hb[HBN]; static float g_hx[HBN], g_hy[HBN]; static uint32_t g_hsw[HBN][4];
static lv_draw_buf_t *g_hpv[HBN]; static uint8_t g_hpv_try[HBN];
static float g_pox, g_poy;                       /* the point of the honeycomb under the middle of the screen */
static int g_hfocus = -1, g_hkept, g_htrial, g_hmode; static uint32_t g_hdead;   /* g_hmode: 0 grid, 1 list */
static u2_theme_t g_tpv; static int g_tpv_has;   /* what was kept before a theme was set: where "back" goes */
static struct { int sx, sy, moved, lng, skip; float ox, oy; } g_hm; static float g_hsn0[2], g_hsn1[2];
static lv_timer_t *g_htm; static int g_hlast = -2; static uint8_t g_hnew[HBN]; static int g_hpopv = 100000, g_hdw, g_hdwf = -1;   /* g_hnew: found, not looked at yet; g_hpopv: ms into the pop-in */
static void hb_layout(void); static void hb_build(void);

static const u2_theme_t *hb_theme(int i){ return i <= 0 ? NULL : &g_tl[i - 1]; }
/* the four colours of a bubble: ground, inner disc, accent dot, rim (what the theme would give the UI) */
static void hb_swatch(const u2_theme_t *t, uint32_t sw[4]){
    u2_roles r = { 0x15161b, 0x1f212c, 0x25283a, 0x2c2f40, 0xf2f3f8, 0xa3a8c0, 0xc98bb0, 0xe0b36a };
    if(t){ if(t->fixed) th_fixed(t, &r); else { if(t->has_base) r.bg = t->base; th_over(t, &r); } }
    sw[0] = r.bg; sw[1] = r.surf; sw[2] = r.a1; sw[3] = r.line;
}
static void hb_cells_pill(int n){   /* the Grid/List switch is a cell of its own, right under the lowest bubble (its row's middle) */
    float my = -1e9; for(int i = 0; i < n; i++) my = fmaxf(my, g_hy[i]);
    float sx = 0; int c = 0; for(int i = 0; i < n; i++) if(g_hy[i] > my - 1.f){ sx += g_hx[i]; c++; }
    g_hx[n] = c ? sx / c : 0; g_hy[n] = my + HB_SP * .78f;
}
static void hb_cells(int n){
    int k = 0; g_hx[0] = g_hy[0] = 0; k = 1;
    for(int ring = 1; k < n && ring < 6; ring++){
        static const int dq[6] = { -1, -1, 0, 1, 1, 0 }, dr[6] = { 1, 0, -1, -1, 0, 1 };
        int q = ring, r = 0;                       /* start east, walk the ring */
        for(int side = 0; side < 6 && k < n; side++) for(int s = 0; s < ring && k < n; s++){
            g_hx[k] = HB_SP * (q + r * .5f); g_hy[k] = HB_SP * .866f * r; k++; q += dq[side]; r += dr[side];
        }
    }
    hb_cells_pill(n);
}
static int hb_nearest(float *dist){
    int bi = 0; float bd = 1e9; int n = g_tn + 2;   /* the switch bubble can be the one in the middle too */
    for(int i = 0; i < n; i++){ float dx = g_hx[i] - g_pox, dy = g_hy[i] - g_poy, d = dx * dx + dy * dy; if(d < bd){ bd = d; bi = i; } }
    if(dist) *dist = sqrtf(bd); return bi;
}
/* a preview.jpg decoded (tjpgd, straight from the file) and cut into a circle at the middle bubble's size, once, when that bubble first reaches the middle */
typedef struct { const uint8_t *p; size_t n, pos; uint8_t *rgb; int w, h; } hbj_t;
static size_t hbj_in(JDEC *jd, uint8_t *buf, size_t n){ hbj_t *j = jd->device; size_t r = j->n - j->pos < n ? j->n - j->pos : n; if(buf) memcpy(buf, j->p + j->pos, r); j->pos += r; return r; }
static int hbj_out(JDEC *jd, void *bm, JRECT *rc){
    hbj_t *j = jd->device; const uint8_t *src = bm; int rw = rc->right - rc->left + 1;
    for(int y = rc->top; y <= rc->bottom; y++) memcpy(j->rgb + ((size_t)y * j->w + rc->left) * 3, src + (size_t)(y - rc->top) * rw * 3, (size_t)rw * 3);
    return 1;
}
static lv_draw_buf_t *hb_load_preview(const char *id, int sz){
    char path[200]; if(u2t_preview_path(id, path, sizeof path) != 0) return NULL;
    lv_draw_buf_t *out = NULL; uint8_t *file = NULL, *rgb = NULL; static uint8_t work[4096];
    if(!u2t_card_begin()) return NULL;
    FILE *f = fopen(path, "rb"); size_t n = 0;
    if(f){ file = malloc(U2T_FILE_CAP); if(file) n = fread(file, 1, U2T_FILE_CAP, f); fclose(f); }
    u2t_card_end();
    if(!file || n < 100){ free(file); return NULL; }
    JDEC jd; hbj_t io = { file, n, 0, NULL, 0, 0 };
    if(jd_prepare(&jd, hbj_in, work, sizeof work, &io) == JDR_OK && jd.width >= 8 && jd.height >= 8 && jd.width <= 512 && jd.height <= 512){
        io.w = jd.width; io.h = jd.height; rgb = io.rgb = malloc((size_t)io.w * io.h * 3);
        if(rgb && jd_decomp(&jd, hbj_out, 0) == JDR_OK && (out = lv_draw_buf_create(sz, sz, LV_COLOR_FORMAT_ARGB8888, 0))){
            int m = io.w < io.h ? io.w : io.h, ox = (io.w - m) / 2, oy = (io.h - m) / 2; float R = sz / 2.f;
            for(int y = 0; y < sz; y++){
                uint32_t *row = (uint32_t *)((uint8_t *)out->data + (size_t)y * out->header.stride);
                for(int x = 0; x < sz; x++){
                    float dx = x + .5f - R, dy = y + .5f - R, a = fminf(1.f, fmaxf(0.f, R - sqrtf(dx * dx + dy * dy)));
                    if(a <= 0){ row[x] = 0; continue; }
                    int sx = ox + (int)((x + .5f) * m / sz), sy = oy + (int)((y + .5f) * m / sz); const uint8_t *p = rgb + ((size_t)sy * io.w + sx) * 3;
                    row[x] = ((uint32_t)lrintf(255 * a) << 24) | ((uint32_t)p[2] << 16) | ((uint32_t)p[1] << 8) | p[0];
                }
            }
            lv_draw_buf_invalidate_cache(out, NULL);
        }
    }
    free(rgb); free(file); return out;
}
/* The honeycomb is a map seen on a sphere: every bubble stays in its own grid square, and the squares are warped (an orthographic view: a point r from the middle of the
 * map lands at 250 sin(r / Rs)). Near the middle nothing changes; towards the edge the squares get smaller and closer together, and at the horizon they have shrunk
 * to nothing and are gone. A bubble's size follows the warp (the smaller of the two ways the square is squeezed), so the gaps between edges stay in proportion. */
#define HB_RH 380.f     /* css px along the map where the horizon is */
#define HB_BASE 114.f   /* a bubble in the middle of the map, before its extra swell */
static float g_cx[HBN], g_cy[HBN], g_cs[HBN];
static void hb_solve(void){
    const float Rs = HB_RH * 2.f / 3.14159265f, k0 = 250.f / Rs;
    for(int i = 0; i <= g_tn + 1; i++){
        float dx = g_hx[i] - g_pox, dy = g_hy[i] - g_poy, r = sqrtf(dx * dx + dy * dy), th = r / Rs;
        if(th >= 1.5707f){ g_cx[i] = 250; g_cy[i] = 250; g_cs[i] = 0; continue; }
        float rs = 250.f * sinf(th), tg = r > 1e-3f ? rs / r : k0, rad = k0 * cosf(th), m = rad < tg ? rad : tg;
        g_cx[i] = 250 + dx * tg; g_cy[i] = 250 + dy * tg;
        float sdx = g_cx[i] - 250, sdy = g_cy[i] - 250, t = 1.f - sqrtf(sdx * sdx + sdy * sdy) / HB_SP; t = t < 0 ? 0 : t > 1 ? 1 : t;
        g_cs[i] = HB_BASE * m + (HB_HERO - HB_BASE) * t * t * (3 - 2 * t) * m;   /* the middle one swells with its nearness to the middle: purely visual */
        if(g_hpopv < 100000){ float wd = hypotf(g_hx[i] - g_pox, g_hy[i] - g_poy), q = (g_hpopv - wd / HB_SP * 90.f) / 450.f; q = q < 0 ? 0 : q > 1 ? 1 : q; float e = q - 1.f; g_cs[i] *= 1.f + 2.70158f * e * e * e + 1.70158f * e * e; }   /* every time the page opens the bubbles pop in (ease out back), the middle first and the rim after */
    }
}
static void hb_pos(int i, float *px, float *py, float *psz, float *pd){
    *px = g_cx[i]; *py = g_cy[i]; *psz = g_cs[i]; float dx = *px - 250, dy = *py - 250; *pd = sqrtf(dx * dx + dy * dy);
}
static void hb_layout(void);
static uint8_t g_hord[HBN];   /* the order the bubbles are stacked in: the nearer the middle, the higher */
static void hb_sub(int f){ char b[96], t[72], nw[40]; snprintf(nw, sizeof nw, "%s  \xc2\xb7  ", tr("NEW"));
    if(f > g_tn) snprintf(b, sizeof b, "%s", tr("Every theme in a list")); else if(f == 0) b[0] = 0; else if(g_tl[f - 1].bad) snprintf(b, sizeof b, "%s", tr("Tap to see why it is refused"));
    else if(g_tl[f - 1].author[0]) snprintf(b, sizeof b, "%s%s", g_hnew[f] ? nw : "", u2sub(t, sizeof t, tr("by %s"), "%s", g_tl[f - 1].author)); else snprintf(b, sizeof b, "%s", g_hnew[f] ? tr("NEW") : ""); lv_label_set_text(g_hsub, b); }
static void hb_text(void){
    if(!g_hname) return; int f = g_hfocus < 0 ? 0 : g_hfocus; int sw = f > g_tn;
    if(f != g_hlast){ int first = g_hlast == -2; g_hlast = f;
        lv_label_set_text(g_hname, sw ? tr("List view") : f == 0 ? tr("Default") : g_tl[f - 1].name);
        hb_sub(f);
        lv_anim_delete(g_hsub, ft_rise_exec);
        lv_anim_delete(g_hname, ft_rise_exec);   /* the name climbs in while it fades up, like the artist under an album; the author follows a beat later */
        if(first){ lv_obj_set_style_translate_y(g_hname, 0, 0); lv_obj_set_style_text_opa(g_hname, LV_OPA_COVER, 0); lv_obj_set_style_translate_y(g_hsub, 0, 0); lv_obj_set_style_text_opa(g_hsub, LV_OPA_COVER, 0); }
        else for(int q = 0; q < 2; q++){ lv_anim_t a; lv_anim_init(&a); lv_anim_set_var(&a, q ? g_hsub : g_hname); lv_anim_set_exec_cb(&a, ft_rise_exec); lv_anim_set_values(&a, 0, 255); lv_anim_set_duration(&a, 240); lv_anim_set_delay(&a, q ? 50 : 0); lv_anim_set_path_cb(&a, lv_anim_path_ease_out); lv_anim_start(&a); } }
    else hb_sub(f);
}
static void hb_snap_cb(void *o, int32_t v){ (void)o; g_pox = g_hsn0[0] + (g_hsn1[0] - g_hsn0[0]) * v / 1000.f; g_poy = g_hsn0[1] + (g_hsn1[1] - g_hsn0[1]) * v / 1000.f; hb_layout(); }
static void hb_snap(int i){
    if(!g_hlay) return; lv_anim_delete(g_hlay, hb_snap_cb);
    g_hsn0[0] = g_pox; g_hsn0[1] = g_poy; g_hsn1[0] = g_hx[i]; g_hsn1[1] = g_hy[i];
    lv_anim_t a; lv_anim_init(&a); lv_anim_set_var(&a, g_hlay); lv_anim_set_exec_cb(&a, hb_snap_cb); lv_anim_set_values(&a, 0, 1000);
    lv_anim_set_duration(&a, 240); lv_anim_set_path_cb(&a, lv_anim_path_ease_out); lv_anim_start(&a);
}

/* "Keep These Changes?": the title, one line that counts down, and two big buttons. Keep saves; Revert, the time running out, or leaving the screen goes back. */
static lv_obj_t *g_hcard, *g_hcsub;
static void hb_card_close(void){ if(g_hcard){ lv_obj_delete(g_hcard); g_hcard = NULL; g_hcsub = NULL; } }
static void hb_back(void); static void hb_keep(void); static void hb_seen_save(void);
static void hb_undo_tap(lv_event_t *e){ (void)e; hb_back(); }
static void hb_keep_tap(lv_event_t *e){ (void)e; hb_keep(); }
static void hb_card(void){
    if(!g_htrial || g_hpunch < 1000){ if(!g_htrial) hb_card_close(); return; }   /* the card waits for the punch-in to finish */
    int32_t left = (int32_t)(g_hdead - lv_tick_get()); if(left < 0) left = 0; if(left > 5000) left = 5000;
    if(!g_hcard){
        lv_obj_t *top = lv_layer_top(); if(!top) return;
        lv_obj_t *sc = R_(top, 0, 0, 500, 500, 0, 0, LV_OPA_TRANSP); g_hcard = sc; lv_obj_add_flag(sc, LV_OBJ_FLAG_CLICKABLE);   /* nothing behind the card can be touched */
        lv_obj_t *p = R_(sc, 60, 104, 380, 292, 44, u2r()->surf, LV_OPA_COVER);
        T_(p, tr("Keep These Changes?"), 27, 700, u2r()->text, LV_OPA_COVER, 0, 26, 380, 36, LV_TEXT_ALIGN_CENTER);
        g_hcsub = T_(p, u2fmt((char[96]){0}, 96, tr("Theme will revert in %d"), 5), 21, 500, u2r()->mute, LV_OPA_COVER, 0, 74, 380, 28, LV_TEXT_ALIGN_CENTER);
        lv_obj_t *u = R_(p, 20, 130, 140, 134, 40, u2r()->row, LV_OPA_COVER); T_(u, tr("Revert"), 26, 600, u2r()->text, LV_OPA_COVER, 0, 0, 140, 134, LV_TEXT_ALIGN_CENTER); hit(u, hb_undo_tap, NULL);
        lv_obj_t *k = R_(p, 172, 130, 188, 134, 40, u2r()->a1, LV_OPA_COVER); T_(k, tr("Keep"), 36, 700, u2r()->bg, LV_OPA_COVER, 0, 0, 188, 134, LV_TEXT_ALIGN_CENTER); hit(k, hb_keep_tap, NULL);
    }
    if(g_hcsub){ char b[96]; u2fmt(b, sizeof b, tr("Theme will revert in %d"), (int)((left + 999) / 1000)); lv_label_set_text(g_hcsub, b); }
}
/* punching into a theme: the tapped bubble swells until it fills the screen while the others shrink away, then the card asks */
static void hb_punch_cb(void *o, int32_t v){ (void)o; g_hpunch = v; if(g_htrial && v < 1000) g_hdead = lv_tick_get() + 5000; hb_layout(); }
static void hb_punch_done(lv_anim_t *a){ (void)a; if(g_htrial){ g_hdead = lv_tick_get() + 5000; hb_card(); } }
static void hb_punch(int to){
    lv_anim_delete(&g_hpunch, hb_punch_cb); if(!g_hlay || g_hmode){ g_hpunch = to; return; }
    lv_anim_t a; lv_anim_init(&a); lv_anim_set_var(&a, &g_hpunch); lv_anim_set_exec_cb(&a, hb_punch_cb); lv_anim_set_values(&a, g_hpunch, to);
    lv_anim_set_duration(&a, to ? 340 : 260); lv_anim_set_path_cb(&a, to ? lv_anim_path_ease_in_out : lv_anim_path_ease_out); if(to) lv_anim_set_completed_cb(&a, hb_punch_done); lv_anim_start(&a);
}
static void hb_home(void *ud){ (void)ud; if(A && A->menu) A->menu(-1); }
static void hb_try(int f){   /* the tapped theme: Default is just set; anything else is tried for 5 s */
    if(f == 0 && !g_htrial){
        th_set(NULL); u2t_keep(NULL); g_hkept = 0; g_tpv_has = 0; u2_toast(tr("Default theme")); later(hb_home, NULL, 380); return; }
    if(g_tl[f - 1].bad){ char m[112]; snprintf(m, sizeof m, "%s: %s", tr("Theme refused"), g_tl[f - 1].err); toast_show(m, 1); return; }   /* its theme.json failed at scan: say which key */
    if(u2t_audit(g_tl[f - 1].id) != 0){ char m[128]; snprintf(m, sizeof m, "%s: %s", tr("Theme refused"), u2t_err()); toast_show(m, 1); return; }   /* only plain, small, few files */
    if(!g_htrial){ g_tpv_has = g_tov != NULL; if(g_tov) g_tpv = *g_tov; }
    g_htrial = 1; g_hpick = f; hb_card_close(); th_set(f == 0 ? NULL : hb_theme(f));
    if(g_hmode == 0 && g_hlay) hb_punch(1000); else { g_hpunch = 1000; g_hdead = lv_tick_get() + 5000; hb_card(); }
}
static void hb_back(void){   /* back to what was kept; the view stays where it was */
    g_htrial = 0; th_set(g_tpv_has ? &g_tpv : NULL); hb_card_close();
    if(g_hmode == 0 && g_hlay) hb_punch(0); else g_hpunch = 0;
    g_hpick = -1; hb_text();
}
static void hb_keep(void){
    int f = g_hpick < 0 ? g_hfocus : g_hpick; g_htrial = 0; g_hkept = f;
    if(u2t_keep(f == 0 ? NULL : hb_theme(f)) == 0) u2_toast(tr("Theme set")); else u2_toast(tr("Kept until restart"));
    if(f != 0) rev_arm(); else g_rev = 0;
    g_tpv_has = g_tov != NULL; if(g_tov) g_tpv = *g_tov;
    hb_card_close(); later(hb_home, NULL, 380);   /* set: on to the menu */
}
static void hb_seen_save(void){
    FILE *f = fopen(U2T_SEEN, "wb"); if(!f) return;
    for(int i = 0; i < g_tn; i++) if(!g_hnew[i + 1]) fprintf(f, "%s\n", g_tl[i].id);
    fclose(f);
}
/* ---- list view: rows with a round preview; the row in the middle is bigger, every row pops in like the grid's bubbles ---- */
#define HL_ROW 104.f    /* css px between rows */
#define HL_TOP 150.f    /* css px of space above the first row, so any row can reach the middle */
#define HL_Y0 30.f      /* where the scroller starts on the screen */
static void hb_list_upd(void){
    if(!g_hlsc || g_hmode != 1) return; int sy = (int)lv_obj_get_scroll_y(g_hlsc);
    for(int i = 0; i <= g_tn; i++){
        hb_t *b = &g_hb[i]; if(!b->disc || !g_hrow[i]) continue;
        float yc = HL_TOP + i * HL_ROW + HL_ROW / 2 - sy / 0.72f + HL_Y0, t = 1.f - fminf(1.f, fabsf(yc - 235.f) / 130.f); t = t * t * (3 - 2 * t);
        float q = (g_hpopv - i * 55.f) / 420.f; q = q < 0 ? 0 : q > 1 ? 1 : q; float e = q - 1.f, pop = g_hpopv >= 100000 ? 1.f : 1.f + 2.70158f * e * e * e + 1.70158f * e * e;
        float sz = (74.f + 22.f * t) * pop; int D = S(sz); if(D < 1) D = 1;
        int o = (int)(255 * fminf(1.f, q * 1.6f)), cell = S(96);
        lv_obj_set_size(b->disc, D, D); lv_obj_set_pos(b->disc, S(36) + (cell - D) / 2, (S(HL_ROW) - D) / 2);
        lv_obj_set_style_bg_opa(b->disc, o, 0); if(i == g_hkept) lv_obj_set_style_outline_opa(b->disc, o, 0);
        int ID = D * 56 / 100; lv_obj_set_size(b->inner, ID, ID); lv_obj_set_pos(b->inner, (D - ID) / 2 - D / 12, (D - ID) / 2 - D / 12); lv_obj_set_style_bg_opa(b->inner, o, 0);
        int DD = D * 26 / 100; lv_obj_set_size(b->dot, DD, DD); lv_obj_set_pos(b->dot, D * 56 / 100, D * 56 / 100); lv_obj_set_style_bg_opa(b->dot, o, 0);
        if(b->img){ int hs = S(HB_HERO); lv_obj_set_pos(b->img, (D - hs) / 2, (D - hs) / 2); lv_image_set_scale(b->img, 256 * D / hs); lv_obj_set_style_image_opa(b->img, o, 0); }
        if(g_hrn[i]){ lv_obj_set_style_text_opa(g_hrn[i], o, 0); lv_obj_set_style_text_opa(g_hrs[i], o * 200 / 255, 0); }
    }
    if(g_hgsb){   /* the rim bar's held letter: the row in the middle */
        int k = (int)floorf((sy / 0.72f + 235.f - HL_Y0 - HL_TOP) / HL_ROW); if(k < 0) k = 0; if(k > g_tn) k = g_tn;
        int mx = (int)lv_obj_get_scroll_bottom(g_hlsc) + sy; if(mx < 1) mx = 1; char l[2]; letter_of(k == 0 ? "Default" : g_tl[k - 1].name, l);
        bub_show(&((gsb_t *)g_hgsb)->sb, (float)sy / mx, l);
    }
}
static void hb_list_scroll(lv_event_t *e){ (void)e; hb_list_upd(); }
static void hb_pop_cb(void *o, int32_t v){ (void)o; g_hpopv = v; if(g_hmode == 0) hb_layout(); else hb_list_upd(); }
static void hb_tick(lv_timer_t *t){
    (void)t; if(!g_throot) return;
    if(g_htrial){
        if(lv_obj_has_flag(g_throot, LV_OBJ_FLAG_HIDDEN)){ hb_back(); return; }   /* left the screen without keeping */
        if(g_hpunch >= 1000 && (int32_t)(g_hdead - lv_tick_get()) <= 0){ hb_back(); u2_toast(tr("Theme reverted")); return; }
        hb_card();
    }
    if(g_hmode == 0 && g_hfocus >= 0 && g_hnew[g_hfocus]){   /* a find counts as collected once you have looked at it for a moment */
        if(g_hdwf != g_hfocus){ g_hdwf = g_hfocus; g_hdw = 0; }
        if(++g_hdw >= 8){ g_hnew[g_hfocus] = 0; g_hdw = 0; hb_seen_save(); if(g_hname) { g_hlast = -2; hb_text(); } }
    } else g_hdwf = -1;
    if(g_hmode == 0){ for(int i = 1; i <= g_tn; i++) if(!g_hpv_try[i] && g_hb[i].disc && !lv_obj_has_flag(g_hb[i].disc, LV_OBJ_FLAG_HIDDEN)){ hb_layout(); break; } }   /* a picture still to load: the layout loads one per pass */
    if(g_hmode == 1){   /* list view: pictures arrive one per tick */
        for(int i = 1; i <= g_tn; i++) if(!g_hpv_try[i] && g_hb[i].disc){
            g_hpv_try[i] = 1; g_hpv[i] = hb_load_preview(g_tl[i - 1].id, S(HB_HERO));
            if(g_hpv[i]){ hb_t *b = &g_hb[i]; b->img = lv_image_create(b->disc); lv_image_set_src(b->img, g_hpv[i]); lv_obj_remove_flag(b->img, LV_OBJ_FLAG_CLICKABLE);
                lv_image_set_pivot(b->img, S(HB_HERO) / 2, S(HB_HERO) / 2); lv_obj_add_flag(b->inner, LV_OBJ_FLAG_HIDDEN); lv_obj_add_flag(b->dot, LV_OBJ_FLAG_HIDDEN); hb_list_upd(); }
            break; }
    }
}
static uint8_t g_hord[HBN];   /* the order the bubbles are stacked in: the nearer the middle, the higher */
static void hb_layout(void){
    if(!g_hlay || g_hmode) return; int n = g_tn + 1; float dn; int near = hb_nearest(&dn); int loaded = 0;
    float dist[HBN]; hb_solve();
    float p = g_hpunch / 1000.f; p = p * p * (3 - 2 * p);   /* the punch: 0 = the grid, 1 = the tapped bubble fills the screen */
    int pk = g_htrial ? g_hpick : -1;
    if(p > 0 && pk >= 0) for(int i = 0; i < n; i++){
        if(i == pk){ float sz = g_cs[i] + (600.f - g_cs[i]) * p; g_cx[i] += (250 - g_cx[i]) * p; g_cy[i] += (250 - g_cy[i]) * p; g_cs[i] = sz; }
        else g_cs[i] *= (1.f - p);
    }
    for(int i = 0; i < n; i++){
        hb_t *b = &g_hb[i]; if(!b->disc) continue;
        float cx, cy, sz, d; hb_pos(i, &cx, &cy, &sz, &d); dist[i] = (i == pk && p > 0) ? -1.f : d;
        float fo = fminf(1.f, fmaxf(0.f, (sz - 1.f) / 3.f));
        if(sz < 1.5f || fo < .03f || cx < -330 || cx > 830 || cy < -330 || cy > 830){ lv_obj_add_flag(b->disc, LV_OBJ_FLAG_HIDDEN); continue; }
        lv_obj_remove_flag(b->disc, LV_OBJ_FLAG_HIDDEN);
        int D = S(sz), x0 = S(cx) - D / 2, y0 = S(cy) - D / 2, o = (int)(255 * fo);
        lv_obj_set_size(b->disc, D, D); lv_obj_set_pos(b->disc, x0, y0);
        lv_obj_set_style_bg_opa(b->disc, o, 0); if(i == g_hkept) lv_obj_set_style_outline_opa(b->disc, o, 0);   /* fades per part: a faded parent would need a layer of its own */
        int ID = D * 56 / 100; lv_obj_set_size(b->inner, ID, ID); lv_obj_set_pos(b->inner, (D - ID) / 2 - D / 12, (D - ID) / 2 - D / 12); lv_obj_set_style_bg_opa(b->inner, o, 0);
        int DD = D * 26 / 100; lv_obj_set_size(b->dot, DD, DD); lv_obj_set_pos(b->dot, D * 56 / 100, D * 56 / 100); lv_obj_set_style_bg_opa(b->dot, o, 0);
        if(i > 0 && g_hpv[i] == NULL && !g_hpv_try[i] && !loaded && d < 290){   /* a theme's own picture: loaded the first time it comes into view (one per pass; the tick keeps passing until all are in) */
            loaded = 1; g_hpv_try[i] = 1; g_hpv[i] = hb_load_preview(g_tl[i - 1].id, S(HB_HERO));
            if(g_hpv[i]){ b->img = lv_image_create(b->disc); lv_image_set_src(b->img, g_hpv[i]); lv_obj_remove_flag(b->img, LV_OBJ_FLAG_CLICKABLE); lv_image_set_pivot(b->img, S(HB_HERO) / 2, S(HB_HERO) / 2); }
        }
        if(i == pk && p > 0){   /* the bubble that is being punched into turns into the theme's own ground */
            lv_obj_set_style_bg_color(b->disc, C(mixc(g_hsw[i][1], g_hsw[i][0], p)), 0);
            if(b->img) lv_obj_set_style_image_opa(b->img, (int)(o * (1.f - p)), 0);
            lv_obj_set_style_bg_opa(b->inner, (int)(o * (1.f - p)), 0); lv_obj_set_style_bg_opa(b->dot, (int)(o * (1.f - p)), 0);
        } else if(b->img){   /* the picture IS the bubble: drawn at the hero size and scaled with it */
            int hs = S(HB_HERO); lv_obj_set_pos(b->img, (D - hs) / 2, (D - hs) / 2); lv_image_set_scale(b->img, 256 * D / hs); lv_obj_set_style_image_opa(b->img, o, 0);
            lv_obj_add_flag(b->inner, LV_OBJ_FLAG_HIDDEN); lv_obj_add_flag(b->dot, LV_OBJ_FLAG_HIDDEN);
        }
        if(b->img && i == pk && p > 0){ int hs = S(HB_HERO); lv_obj_set_pos(b->img, (D - hs) / 2, (D - hs) / 2); lv_image_set_scale(b->img, 256 * D / hs); }
    }
    g_hfocus = pk >= 0 ? pk : near;
    if(g_hpill && !g_hmode){   /* the switch bubble: a pill that is part of the map, sized by the same warp */
        float cx, cy, sz, d; hb_pos(g_tn + 1, &cx, &cy, &sz, &d);
        if(sz < 6 || p > .02f || cx < -330 || cx > 830 || cy < -330 || cy > 830) lv_obj_add_flag(g_hpill, LV_OBJ_FLAG_HIDDEN);
        else { int w = S(sz * 1.7f), h = S(sz * .42f); lv_obj_remove_flag(g_hpill, LV_OBJ_FLAG_HIDDEN); lv_obj_set_size(g_hpill, w, h); lv_obj_set_pos(g_hpill, S(cx) - w / 2, S(cy) - h / 2); lv_obj_set_style_radius(g_hpill, h / 2, 0);
            int to = sz < 70.f ? 0 : (int)(255 * fminf(1.f, (sz - 70.f) / 30.f)); lv_obj_set_style_text_opa(g_hpilll, to, 0); lv_obj_set_width(g_hpilll, w); lv_obj_align(g_hpilll, LV_ALIGN_CENTER, 0, 0); }
    }
    {   /* the glow: soft rings behind whichever bubble is the pick (the one in the middle, or the one being punched into) */
        float gx, gy, gs, gd; hb_pos(g_hfocus, &gx, &gy, &gs, &gd); float k = pk >= 0 ? 1.f : fmaxf(0.f, 1.f - dn / 90.f); k *= (1.f - p); if(g_hfocus > g_tn) k = 0;
        if(g_hglow[0]){
            int D = S(gs * 1.4f); if(k < .03f || D < 4){ lv_obj_add_flag(g_hglow[0], LV_OBJ_FLAG_HIDDEN); }
            else { lv_obj_remove_flag(g_hglow[0], LV_OBJ_FLAG_HIDDEN); lv_obj_set_pos(g_hglow[0], S(gx) - GLOW_N / 2, S(gy) - GLOW_N / 2); lv_image_set_scale(g_hglow[0], 256 * D / GLOW_N);
                lv_obj_set_style_image_recolor(g_hglow[0], C(K_LIGHT), 0); lv_obj_set_style_image_recolor_opa(g_hglow[0], LV_OPA_COVER, 0); lv_obj_set_style_image_opa(g_hglow[0], (int)(255 * k), 0); }
        }
    }
    uint8_t ord[HBN]; for(int i = 0; i < n; i++) ord[i] = (uint8_t)i;
    for(int i = 1; i < n; i++){ uint8_t v = ord[i]; int j = i - 1; while(j >= 0 && dist[ord[j]] < dist[v]){ ord[j + 1] = ord[j]; j--; } ord[j + 1] = v; }   /* far first, near last */
    int chg = 0; for(int i = 0; i < n; i++) if(ord[i] != g_hord[i]){ chg = 1; break; }
    if(chg){ for(int i = 0; i < n; i++){ g_hord[i] = ord[i];                  if(g_hb[ord[i]].disc) lv_obj_move_foreground(g_hb[ord[i]].disc); }
             g_hglf = -9;
             if(g_hpill && !g_hmode) lv_obj_move_foreground(g_hpill);
             if(g_hscrim) lv_obj_move_foreground(g_hscrim); if(g_hname) lv_obj_move_foreground(g_hname); if(g_hsub) lv_obj_move_foreground(g_hsub); }
    if(g_hglow[0] && g_hglf != g_hfocus && g_hfocus >= 0 && g_hfocus <= g_tn && g_hb[g_hfocus].disc){   /* the glow sits over the other bubbles, right under the one it belongs to (the map's pick, not the screen's nearest) */
        int gi = (int)lv_obj_get_index(g_hglow[0]), di = (int)lv_obj_get_index(g_hb[g_hfocus].disc); lv_obj_move_to_index(g_hglow[0], gi < di ? di - 1 : di); g_hglf = g_hfocus; }
    if(g_hname){ if(p > .02f){ lv_obj_add_flag(g_hname, LV_OBJ_FLAG_HIDDEN); lv_obj_add_flag(g_hsub, LV_OBJ_FLAG_HIDDEN); } else { lv_obj_remove_flag(g_hname, LV_OBJ_FLAG_HIDDEN); lv_obj_remove_flag(g_hsub, LV_OBJ_FLAG_HIDDEN); } }
    hb_text();
}
/* touch and hold: Grid View / List View (the button at the bottom does the same) */
static lv_obj_t *g_hvm;
static void hb_view_save(void){ FILE *f = fopen(U2T_VIEW, "wb"); if(f){ fputs(g_hmode ? "list\n" : "grid\n", f); fclose(f); } }
static void hb_vm_close(void){ if(g_hvm){ lv_obj_delete(g_hvm); g_hvm = NULL; } }
static void hb_set_mode(int m){ if(m == g_hmode) return; g_hmode = m; hb_view_save(); g_hpopv = 0; { lv_anim_t a; lv_anim_init(&a); lv_anim_set_var(&a, &g_hpopv); lv_anim_set_exec_cb(&a, hb_pop_cb); int T = (m ? g_tn * 55 + 600 : 1000); lv_anim_set_values(&a, 0, T); lv_anim_set_duration(&a, T); lv_anim_set_path_cb(&a, lv_anim_path_linear); lv_anim_delete(&g_hpopv, hb_pop_cb); lv_anim_start(&a); } hb_build(); }
static void hb_vm_pick(lv_event_t *e){ int m = (int)(intptr_t)lv_event_get_user_data(e); hb_vm_close(); hb_set_mode(m); }
static void hb_switch_tap(lv_event_t *e){ (void)e; hb_set_mode(!g_hmode); }
static void hb_vm_dismiss(lv_event_t *e){ (void)e; hb_vm_close(); }
static void hb_vm_open(void){
    hb_vm_close(); lv_obj_t *top = lv_layer_top(); if(!top) return;
    lv_obj_t *sc = R_(top, 0, 0, 500, 500, 0, 0x000000, 120); g_hvm = sc; lv_obj_add_flag(sc, LV_OBJ_FLAG_CLICKABLE); hit(sc, hb_vm_dismiss, NULL);
    lv_obj_t *p = R_(sc, 90, 150, 320, 200, 40, 0x232326, 250); lv_obj_remove_flag(p, LV_OBJ_FLAG_CLICKABLE);
    static const char *const nm[2] = { "Grid View", "List View" };
    for(int m = 0; m < 2; m++){
        lv_obj_t *r = R_(p, 0, m * 100, 320, 100, 0, 0, LV_OPA_TRANSP); T_(r, tr(nm[m]), 28, 600, 0xffffff, LV_OPA_COVER, 36, 28, 220, 40, LV_TEXT_ALIGN_LEFT);
        if(m == g_hmode) R_(r, 262, 36, 28, 28, -1, 0xffffff, LV_OPA_COVER);
        hit(r, hb_vm_pick, (void *)(intptr_t)m);
    }
    R_(p, 28, 99, 264, 2, 0, 0x4a4a50, LV_OPA_COVER);
}
static void hb_ev(lv_event_t *e){
    lv_event_code_t c = lv_event_get_code(e); lv_indev_t *in = lv_indev_active(); if(!in) return;
    lv_point_t p; lv_indev_get_point(in, &p);
    if(g_htrial) return;   /* the card is up: the grid waits */
    if(c == LV_EVENT_PRESSED) g_hm.skip = p.x < S(44);   /* a drag from the left edge is the back gesture: the bubbles stay where they are */
    if(g_hm.skip){ if(c == LV_EVENT_RELEASED || c == LV_EVENT_PRESS_LOST) g_hm.skip = 0; return; }
    if(c == LV_EVENT_PRESSED){ lv_anim_delete(g_hlay, hb_snap_cb); g_hm.sx = p.x; g_hm.sy = p.y; g_hm.ox = g_pox; g_hm.oy = g_poy; g_hm.moved = 0; g_hm.lng = 0; }
    else if(c == LV_EVENT_LONG_PRESSED){ if(!g_hm.moved){ g_hm.lng = 1; hb_vm_open(); } }
    else if(c == LV_EVENT_PRESSING){
        float dx = (p.x - g_hm.sx) / 0.72f, dy = (p.y - g_hm.sy) / 0.72f;
        if((fabsf(dx) > 10 || fabsf(dy) > 10) && !g_hm.moved && !g_hm.lng && mouse_claim(M_WHEEL, g_hlay)) g_hm.moved = 1;
        if(g_hm.moved){
            float mnx = 1e9, mxx = -1e9, mny = 1e9, mxy = -1e9; for(int i = 0; i <= g_tn + 1; i++){ mnx = fminf(mnx, g_hx[i]); mxx = fmaxf(mxx, g_hx[i]); mny = fminf(mny, g_hy[i]); mxy = fmaxf(mxy, g_hy[i]); }
            g_pox = fminf(mxx + 40, fmaxf(mnx - 40, g_hm.ox - dx)); g_poy = fminf(mxy + 40, fmaxf(mny - 40, g_hm.oy - dy)); hb_layout();
        }
    } else if(c == LV_EVENT_PRESS_LOST){ mouse_release(M_WHEEL, g_hlay); if(g_hm.moved) hb_snap(hb_nearest(NULL));
    } else if(c == LV_EVENT_RELEASED){
        mouse_release(M_WHEEL, g_hlay);
        if(g_hm.lng) return;
        if(g_hm.moved){ hb_snap(hb_nearest(NULL)); return; }
        float tx = p.x / 0.72f, ty = p.y / 0.72f; int pick = -1; float bd = 1e9;       /* a tap: the bubble under the finger */
        for(int i = 0; i <= g_tn; i++){ float cx, cy, sz, dd; hb_pos(i, &cx, &cy, &sz, &dd); float d = sqrtf((tx - cx) * (tx - cx) + (ty - cy) * (ty - cy)); if(sz > 8 && d < sz * .5f + 6 && d < bd){ bd = d; pick = i; } }
        { float cx, cy, sz, dd; hb_pos(g_tn + 1, &cx, &cy, &sz, &dd); if(sz > 20 && fabsf(tx - cx) < sz * .85f + 6 && fabsf(ty - cy) < sz * .21f + 10){ hb_set_mode(1); return; } }
        if(pick < 0) return;
        if(pick == g_hkept){ if(g_hb[pick].disc) pulse(g_hb[pick].disc, 10); }
        else hb_try(pick);   /* any bubble, not just the middle one: straight into the confirmation */
    }
}
static void hb_row_tap(lv_event_t *e){ int i = (int)(intptr_t)lv_event_get_user_data(e); if(i != g_hkept) hb_try(i); }
static void hb_row_hold(lv_event_t *e){ (void)e; hb_vm_open(); }
static void hb_img_for(int i){   /* a picture that is already decoded goes straight back on its bubble when the view is rebuilt */
    hb_t *b = &g_hb[i]; if(i <= 0 || !g_hpv[i] || !b->disc) return;
    b->img = lv_image_create(b->disc); lv_image_set_src(b->img, g_hpv[i]); lv_obj_remove_flag(b->img, LV_OBJ_FLAG_CLICKABLE); lv_image_set_pivot(b->img, S(HB_HERO) / 2, S(HB_HERO) / 2);
    lv_obj_add_flag(b->inner, LV_OBJ_FLAG_HIDDEN); lv_obj_add_flag(b->dot, LV_OBJ_FLAG_HIDDEN);
}
static void hb_build(void){
    lv_obj_t *root = g_throot; hb_card_close(); hb_vm_close(); lv_anim_delete(&g_hpunch, hb_punch_cb); g_hpunch = 0; lv_obj_clean(root); root_bg(root, 0x000000); memset(g_hb, 0, sizeof g_hb); memset(g_hord, 255, sizeof g_hord); memset(g_hrow, 0, sizeof g_hrow);
    g_hlay = NULL; g_hname = g_hsub = NULL; g_hscrim = g_hpill = g_hlsc = g_hgsb = NULL; g_hglow[0] = g_hglow[1] = g_hglow[2] = NULL; g_hpick = -1;
    int sv = g_nobind; g_nobind = 1;   /* a bubble shows ITS theme: it must not follow the one on screen */
    { lv_obj_t *bk = R_(root, 0, 0, 500, 500, 0, 0x000000, LV_OPA_COVER); (void)bk; }   /* pitch black: the panel is OLED. No island on this page: it is its own place. */
    static lv_grad_dsc_t gd; gd.dir = LV_GRAD_DIR_VER; gd.stops_count = 2; gd.stops[0] = (lv_gradient_stop_t){ .color = C(0x000000), .opa = 0, .frac = 0 }; gd.stops[1] = (lv_gradient_stop_t){ .color = C(0x000000), .opa = 240, .frac = 255 };
    if(g_hmode == 0){
        g_hlay = R_(root, 0, 0, 500, 500, 0, 0, LV_OPA_TRANSP); lv_obj_add_flag(g_hlay, LV_OBJ_FLAG_CLICKABLE); lv_obj_add_event_cb(g_hlay, hb_ev, LV_EVENT_ALL, NULL);
        g_hglow[0] = lv_image_create(root); lv_image_set_src(g_hglow[0], glow_img()); lv_obj_remove_flag(g_hglow[0], LV_OBJ_FLAG_CLICKABLE); lv_obj_set_size(g_hglow[0], GLOW_N, GLOW_N); lv_obj_add_flag(g_hglow[0], LV_OBJ_FLAG_HIDDEN);   /* over the other bubbles, just under the picked one */
        for(int i = 0; i <= g_tn; i++){
            hb_swatch(hb_theme(i), g_hsw[i]); hb_t *b = &g_hb[i];
            b->disc = R_(root, 0, 0, 10, 10, -1, g_hsw[i][1], LV_OPA_COVER);
            if(i == g_hkept){ lv_obj_set_style_outline_width(b->disc, 4, 0); lv_obj_set_style_outline_pad(b->disc, 2, 0); lv_obj_set_style_outline_color(b->disc, C(0xffffff), 0); }
            b->inner = R_(b->disc, 0, 0, 10, 10, -1, g_hsw[i][0], LV_OPA_COVER);
            b->dot = R_(b->disc, 0, 0, 10, 10, -1, g_hsw[i][2], LV_OPA_COVER); hb_img_for(i);
        }
        { int sv2 = g_nobind; g_nobind = 1; g_hpill = R_(root, 0, 0, 190, 48, 24, 0x3a3a42, LV_OPA_COVER); lv_obj_remove_flag(g_hpill, LV_OBJ_FLAG_CLICKABLE); g_hpilll = T_(g_hpill, tr("List view"), 22, 600, 0xffffff, LV_OPA_COVER, 0, 0, 190, 30, LV_TEXT_ALIGN_CENTER); lv_obj_add_flag(g_hpill, LV_OBJ_FLAG_HIDDEN); g_nobind = sv2; }
        g_hscrim = R_(root, 0, 320, 500, 180, 0, 0x000000, LV_OPA_COVER); lv_obj_set_style_bg_grad(g_hscrim, &gd, 0); lv_obj_remove_flag(g_hscrim, LV_OBJ_FLAG_CLICKABLE);   /* the bubbles pass behind the name: a dark fade rising from the bottom */
        g_hname = T_(root, "", 46, 700, 0xffffff, LV_OPA_COVER, 75, 360, 350, 56, LV_TEXT_ALIGN_CENTER); lv_label_set_long_mode(g_hname, LV_LABEL_LONG_DOT);   /* the text has the whole bottom now: no button under it */
        g_hsub = T_(root, "", 28, 500, 0x9a9aa2, LV_OPA_COVER, 75, 418, 350, 38, LV_TEXT_ALIGN_CENTER);
        g_hlast = -2; g_hfocus = g_hkept; hb_layout();
    } else {
        lv_obj_t *sc = scroller(root, HL_Y0, 410, LV_DIR_VER); g_hlsc = sc; g_hgsb = g_gsb_last; g_nobind = 1;
        lv_obj_add_event_cb(sc, hb_row_hold, LV_EVENT_LONG_PRESSED, NULL); lv_obj_add_event_cb(sc, hb_list_scroll, LV_EVENT_SCROLL, NULL);
        for(int i = 0; i <= g_tn; i++){
            float y = HL_TOP + i * HL_ROW; hb_swatch(hb_theme(i), g_hsw[i]); hb_t *b = &g_hb[i];
            lv_obj_t *row = R_(sc, 0, y, 500, HL_ROW, 0, 0, LV_OPA_TRANSP); g_hrow[i] = row;
            lv_obj_add_flag(row, LV_OBJ_FLAG_OVERFLOW_VISIBLE);   /* the middle disc swells to 106 css (overshoot) and the kept one carries a ring: 96 + 2*(3+2) px of ring is more than the 104 css row, which cut it off at the top and bottom */
            b->disc = R_(row, 36, 14, 10, 10, -1, g_hsw[i][1], LV_OPA_COVER);
            if(i == g_hkept){ lv_obj_set_style_outline_width(b->disc, 3, 0); lv_obj_set_style_outline_pad(b->disc, 2, 0); lv_obj_set_style_outline_color(b->disc, C(0xffffff), 0); }
            b->inner = R_(b->disc, 0, 0, 10, 10, -1, g_hsw[i][0], LV_OPA_COVER);
            b->dot = R_(b->disc, 0, 0, 10, 10, -1, g_hsw[i][2], LV_OPA_COVER); hb_img_for(i);
            char sb[96]; if(i == 0) sb[0] = 0; else if(g_tl[i - 1].author[0]) u2sub(sb, sizeof sb, tr("by %s"), "%s", g_tl[i - 1].author); else sb[0] = 0;
            g_hrn[i] = T_(row, i == 0 ? tr("Default") : g_tl[i - 1].name, 30, 700, 0xffffff, LV_OPA_COVER, 148, 22, 260, 38, LV_TEXT_ALIGN_LEFT);
            g_hrs[i] = T_(row, sb, 20, 500, 0x9a9aa2, LV_OPA_COVER, 148, 62, 260, 28, LV_TEXT_ALIGN_LEFT);
            hit(row, hb_row_tap, (void *)(intptr_t)i);
        }
        { float py = HL_TOP + (g_tn + 1) * HL_ROW + 6; g_hpill = R_(sc, 155, py, 190, 48, 24, 0x3a3a42, LV_OPA_COVER); g_hpilll = T_(g_hpill, tr("Grid view"), 22, 600, 0xffffff, LV_OPA_COVER, 0, 9, 190, 30, LV_TEXT_ALIGN_CENTER); hit(g_hpill, hb_switch_tap, NULL);   /* the end of the list: a button you scroll to */
          R_(sc, 0, py + 48 + 150, 4, 4, 0, 0, LV_OPA_TRANSP); }
        { lv_obj_t *t = R_(root, 0, 0, 500, 130, 0, 0x000000, LV_OPA_COVER); static lv_grad_dsc_t gt; gt.dir = LV_GRAD_DIR_VER; gt.stops_count = 2; gt.stops[0] = (lv_gradient_stop_t){ .color = C(0x000000), .opa = 240, .frac = 0 }; gt.stops[1] = (lv_gradient_stop_t){ .color = C(0x000000), .opa = 0, .frac = 255 };
          lv_obj_set_style_bg_grad(t, &gt, 0); lv_obj_remove_flag(t, LV_OBJ_FLAG_CLICKABLE); g_htop = t; }
        g_hscrim = R_(root, 0, 370, 500, 130, 0, 0x000000, LV_OPA_COVER); lv_obj_set_style_bg_grad(g_hscrim, &gd, 0); lv_obj_remove_flag(g_hscrim, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_update_layout(sc); lv_obj_scroll_to_y(sc, S(g_hkept * HL_ROW), LV_ANIM_OFF); hb_list_upd();
    }
    g_nobind = sv;
}
void u2_themes_refresh(void){
    if(!g_throot) return;
    if(g_htrial){ g_htrial = 0; th_set(g_tpv_has ? &g_tpv : NULL); hb_card_close(); }
    for(int i = 0; i < HBN; i++){ if(g_hpv[i]){ lv_draw_buf_destroy(g_hpv[i]); g_hpv[i] = NULL; } g_hpv_try[i] = 0; }
    g_tn = u2t_scan(g_tl, U2T_MAX); if(g_tn < 0) g_tn = 0;
    hb_cells(g_tn + 1);
    { static char seen[U2T_MAX][40]; int ns = 0; FILE *f = fopen(U2T_SEEN, "rb");   /* collecting: whatever is not in the seen list was just found */
      if(f){ char ln[64]; while(ns < U2T_MAX && fgets(ln, sizeof ln, f)){ ln[strcspn(ln, "\r\n")] = 0; snprintf(seen[ns++], 40, "%s", ln); } fclose(f); }
      memset(g_hnew, 0, sizeof g_hnew); int found = 0;
      for(int i = 0; i < g_tn; i++){ int k = 0; for(int s2 = 0; s2 < ns; s2++) if(!strcmp(seen[s2], g_tl[i].id)){ k = 1; break; } if(!k){ g_hnew[i + 1] = 1; found++; } }
      if(found){ char m[96]; u2fmt(m, sizeof m, tr(found == 1 ? "Found 1 new theme" : "Found %d new themes"), found); u2_toast(m); } }
    g_hkept = 0; if(g_tov) for(int i = 0; i < g_tn; i++) if(!strcmp(g_tl[i].id, g_tov_s.id)){ g_hkept = i + 1; break; }
    g_tpv_has = g_tov != NULL; if(g_tov) g_tpv = *g_tov;
    g_pox = g_hx[g_hkept]; g_poy = g_hy[g_hkept]; g_htrial = 0;
    lv_anim_delete(&g_hpopv, hb_pop_cb); g_hpopv = 0;   /* the intro plays every time the page opens */
    hb_build(); hb_text();
    { lv_anim_t a; lv_anim_init(&a); lv_anim_set_var(&a, &g_hpopv); lv_anim_set_exec_cb(&a, hb_pop_cb); int T = g_hmode ? g_tn * 55 + 600 : 1000; lv_anim_set_values(&a, 0, T); lv_anim_set_duration(&a, T); lv_anim_set_path_cb(&a, lv_anim_path_linear); lv_anim_start(&a); }
    if(!g_htm){ g_htm = lv_timer_create(hb_tick, 100, NULL); vt_dark(g_htm); }
}
void u2_themes_create(lv_obj_t *root){
    g_throot = root; g_tn = 0; hb_cells(1); g_pox = g_poy = 0; g_hkept = 0; g_hpopv = 100000;
    { char b[16] = ""; FILE *f = fopen(U2T_VIEW, "rb"); if(f){ if(fgets(b, sizeof b, f)) g_hmode = !strncmp(b, "list", 4); fclose(f); } }
    hb_build();
}

/* ---- queue ---------------------------------------------------------------------------------------------------
 * ui2's own queue, written from the prototype's model: ONE list of rows, played songs above the playing one, up next below.
 * Every row is a persistent object with a slot (its target) and a place (where it is drawn now); one timer eases each place toward its slot,
 * so a reorder, a removal, an insertion or a tap is always the same single motion - nothing is rebuilt, nothing snaps back.
 * The playing mark is a fade (a darkened cover and three bobbing dots) on whichever row is playing, never a row that moves.
 * The player's lists (played / up next) stay the truth: the view follows them (qv_sync) and tells them what the person did (A->ql_*). */
#define QMAX  264   /* a little over the brain's 256 rows: one screen row per brain row */
#define QPITCH 100          /* row pitch, css px */
#define QTOP   134          /* first slot, css px */
typedef struct { uint32_t key; int si, uid, play, die; lv_obj_t *row, *hl, *on, *dim, *dot[3], *tl; float y, ty, a, ta, mk, tx; int sy, sa, stx, sm, spl; } qe_t;
static struct {
    lv_obj_t *root, *sc, *hdr, *spacer, *foot; float fh_y, fh_ty; int fh_sy, fh_h, fsig, gap; lv_timer_t *tm; qe_t e[QMAX]; int n, uid, drag, dslot, dk0, dirty, empty, tickn;
    float grab; int fy, last_sy;
    qe_t dying[16]; int nd;
} Q;
static uint32_t g_qscr_t; static int g_qmin; static int g_qfresh;
static void qv_sync(void);
static void qhandle_tap(lv_event_t *e){ (void)e; u2_queue_close(); }
static uint32_t qkey_of(const u2_song *s){ uint32_t h = 5381; for(const char *p = s->title; p && *p; p++) h = h * 33 + (uint8_t)*p; h = h * 33 + '|'; for(const char *p = s->artist; p && *p; p++) h = h * 33 + (uint8_t)*p; return h * 31 + (uint32_t)s->dur_s; }
/* the sequence the player's own lists give: played (oldest first), the playing song, then up next */
static int qv_ok(int s){ return s >= 0 && (s < D->n_songs || (s >= D->ov_from && s < D->ov_from + D->ov_n)); }
/* one screen row per brain row, in the brain's order; a row's identity is the brain's uid, so two songs with the same title are never confused */
static int qv_seq(int *si, uint32_t *key, int *pi){
    int n = 0; *pi = -1; if(!D) return 0;
    if(A && A->uh_n && A->uh_get){ int hn = A->uh_n(); for(int k = 0; k < hn && n < QMAX - 2; k++){ int s = A->uh_get(k); if(qv_ok(s)){ si[n] = s; uint32_t u = A->q_uid ? A->q_uid(0, k) : 0; key[n] = u ? u : qkey_of(&D->songs[s]); n++; } } }
    if(D->now >= 0 && D->now <= D->n_songs){ *pi = n; si[n] = D->now; uint32_t u = A && A->q_uid ? A->q_uid(1, 0) : 0; key[n] = u ? u : qkey_of(&D->songs[D->now]); n++; }
    int nu = (A && A->uq_n) ? A->uq_n() : 0; if(nu > 256) nu = 256;
    for(int k = 0; k < nu && n < QMAX; k++){ int s = A->uq_get ? A->uq_get(k) : -1; if(qv_ok(s)){ si[n] = s; uint32_t u = A->q_uid ? A->q_uid(2, k) : 0; key[n] = u ? u : qkey_of(&D->songs[s]); n++; } }
    return n;
}
static uint32_t qrow_col(const u2_song *s){ (void)s; return u2r()->row; }
/* the fixed header: handle, "Album  3 / 9" (or the empty note); built again whenever the playing song or the count changes */
static void ap_tap(lv_event_t *e);
static void qhdr_auto(lv_obj_t *hdr, int live){   /* the Auto Play row: label left of the switch, knob left = on */
    int on = A && A->ap_on ? A->ap_on() : 0; const char *lb = tr("Auto Play");
    float lw = lv_text_get_width(lb, strlen(lb), FN(28, 700), 0) / 0.72f + 3, tot = lw + 17 + 71, x0 = 250 - tot / 2;
    T_(hdr, lb, 28, 700, K_MUTE, LV_OPA_COVER, x0, 86, lw, 36, LV_TEXT_ALIGN_LEFT);
    float sx = x0 + lw + 17;
    uint32_t tr = on ? u2r()->a2 : u2r()->surf;   /* on: the cover's main (kept vivid); the knob follows the track so a white accent never hides it */
    uint32_t kc = on ? (cr_(tr, 0xffffff) < 2.2f ? mixh(tr, 18) : tow_(tr, .9f)) : K_MUTE;
    { lv_obj_t *trk = R_(hdr, sx, 94, 71, 31, 16, tr, LV_OPA_COVER); skin_box(trk, on ? "aptrkon" : "aptrkoff"); }
    lv_obj_t *kb = R_(hdr, sx + (on ? 71 - 28 : 3), 97, 25, 25, 12.5f, kc, LV_OPA_COVER);
    { const lv_image_dsc_t *kd = u2_sprite(on ? "apknobon" : "apknoboff", S(25)); if(kd){ lv_obj_set_style_bg_opa(kb, LV_OPA_TRANSP, 0); lv_obj_set_style_shadow_opa(kb, 0, 0); lv_obj_t *ki = lv_image_create(kb); lv_image_set_src(ki, kd); lv_obj_remove_flag(ki, LV_OBJ_FLAG_CLICKABLE); skin_tint(ki, kd, kc); skin_place(ki, on ? "apknobon" : "apknoboff", S(25), 0, 0, 1, 1, kb); } }   /* a theme's own knob picture */
    lv_obj_set_style_shadow_width(kb, S(7), 0); lv_obj_set_style_shadow_color(kb, C(0x000000), 0); lv_obj_set_style_shadow_opa(kb, 110, 0); lv_obj_set_style_shadow_offset_y(kb, S(1.5f), 0);
    if(live && A && A->ap_set){ lv_obj_t *h = R_(hdr, x0 - 14, 80, tot + 28, 50, 0, 0, LV_OPA_TRANSP); hit(h, ap_tap, NULL); }
}
static void qhdr_fill(lv_obj_t *hdr, uint32_t tint, int n, const u2_song *ps, int pnum, int live){
    lv_obj_clean(hdr);
    lv_obj_add_flag(R_(hdr, 0, 0, 500, QTOP, 0, tint, LV_OPA_COVER), LV_OBJ_FLAG_CLICKABLE);   /* the header covers the rows scrolled under it: it must take the touch, not pass it to a hidden row */
    { lv_obj_t *gb = R_(hdr, 222, 22, 56, 5, 3, 0xffffff, 77); skin_box(gb, "qgrab"); } hit(R_(hdr, 150, 0, 200, 56, 0, 0, LV_OPA_TRANSP), qhandle_tap, NULL);
    if(n == 0){
        T_(hdr, tr("Queue"), 28, 700, 0xffffff, LV_OPA_COVER, 50, 150, 400, 36, LV_TEXT_ALIGN_CENTER);
        T_(hdr, tr("Nothing queued yet"), 22, 600, K_MUTE, LV_OPA_COVER, 50, 200, 400, 30, LV_TEXT_ALIGN_CENTER);
        T_(hdr, tr("Swipe a song to play it next or add it"), 17, 500, K_MUTE, 190, 70, 238, 360, 24, LV_TEXT_ALIGN_CENTER);
        qhdr_auto(hdr, live);
        return;
    }
    const char *hd = !ps ? tr("Queue") : tr("Playing next");
    qhdr_auto(hdr, live);
    char cnt[24]; if(ps) snprintf(cnt, sizeof cnt, "%d / %d", pnum, n); else u2cnt(cnt, sizeof cnt, n, "%d song", "%d songs");
    float cw = lv_text_get_width(cnt, strlen(cnt), FN(17, 600), 0) / 0.72f + 2;
    float hw = lv_text_get_width(hd, strlen(hd), FN(28, 700), 0) / 0.72f + 3; if(hw > 250 - cw - 10) hw = 250 - cw - 10;
    float left = 250 - (hw + 8 + cw) / 2;
    T_(hdr, hd, 28, 700, 0xffffff, LV_OPA_COVER, left, 36, hw, 34, LV_TEXT_ALIGN_LEFT);
    T_(hdr, cnt, 17, 600, K_MUTE, LV_OPA_COVER, left + hw + 8, 47, cw, 20, LV_TEXT_ALIGN_LEFT);
}
static int qv_pi(void){ for(int i = 0; i < Q.n; i++) if(Q.e[i].play) return i; return -1; }
static uint32_t qv_tint(void){ return u2r()->bg; }
static void qv_head(void){ if(!Q.hdr || !Q.root) return; uint32_t t = qv_tint(); int pi = qv_pi(); root_bg(Q.root, t); { static lv_obj_t *qfx; if(qfx && lv_obj_is_valid(qfx) && lv_obj_get_parent(qfx) == Q.root) lv_obj_delete(qfx); qfx = ground_fx_s(Q.root, "queue"); } qhdr_fill(Q.hdr, t, Q.n, pi >= 0 ? &D->songs[Q.e[pi].si] : NULL, pi + 1, 1); }
static void qv_slots(void){   /* every row's slot, and the room the scroll needs */
    int g = Q.gap ? Q.gap - 1 : -1, nn = Q.n + (g >= 0);   /* g: a lifted suggestion holds a gap open at this slot */
    for(int i = 0; i < Q.n; i++) Q.e[i].ty = QTOP + (i + (g >= 0 && i >= g)) * QPITCH;
    Q.fh_ty = QTOP + nn * QPITCH;
    if(Q.spacer) lv_obj_set_pos(Q.spacer, 0, S(QTOP + nn * QPITCH + (Q.n ? Q.fh_h : 0) + 90));
}

/* the autoplay footer: a divider, the three mode chips, then the suggestions (dimmed, marked with a loop). One object that eases with the rows. */
static void ap_chip(lv_event_t *e){
    int m = (int)(intptr_t)lv_event_get_user_data(e); if(!A || !A->ap_set_mode || (A->ap_mode && A->ap_mode() == m)) return;
    int n = A->ap_set_mode(m); char b[96]; u2fmt(b, sizeof b, tr("Autoplay added %d songs"), n); u2_toast(n ? b : tr("Autoplay: nothing left to add"));
    Q.dirty = 1;
}
static void ap_tap(lv_event_t *e){
    (void)e; if(!A || !A->ap_on || !A->ap_set) return;
    int on = !A->ap_on(); A->ap_set(on); u2_toast(on ? tr("Autoplay on") : tr("Autoplay off"));
    Q.dirty = 1; qv_head();
}
static void grip_grow(lv_obj_t *g, int on);
static struct { int on, k; lv_obj_t *r; float grab, y0; int fy; } UD;   /* a suggestion lifted by its grip */
static int ua_k_of(int si){ int n = A && A->ua_n ? A->ua_n() : 0; for(int k = 0; k < n; k++) if(A->ua_get && A->ua_get(k) == si) return k; return -1; }   /* suggestions are tracked by song, not by row: a stale row finds nothing */
static void ua_swipe(int si, int right){
    if(!A || !A->ua_act) return; int k = ua_k_of(si); if(k < 0) return;
    if(right){ if(A->uq_n && A->uq_n() >= 128){ u2_toast_err(ERR_QUEUE_FULL, tr("Queue is full")); return; } if(A->ua_act(k, 1, 0)) u2_toast(tr("Playing next")); }
    else if(A->ua_act(k, 0, 0)) u2_toast(tr("Removed"));
    Q.dirty = 1;
}
/* tapping a suggestion: it becomes the real queue's next song, then the player skips forward onto it */
static void ua_tap(lv_event_t *e){
    int si = (int)(intptr_t)lv_event_get_user_data(e); if(!A || !A->ua_play) return;
    if(A->ua_play(si)) Q.dirty = 1;
}
static void uagrip_ev(lv_event_t *e){
    lv_event_code_t c = lv_event_get_code(e); lv_indev_t *in = lv_indev_active(); if(!in || !Q.foot) return;
    lv_point_t p; lv_indev_get_point(in, &p); int k = (int)(intptr_t)lv_event_get_user_data(e);
    lv_obj_t *row = lv_obj_get_parent(lv_event_get_target_obj(e));
    if(c == LV_EVENT_PRESSED){
        if(!mouse_claim(M_UAGRIP, Q.sc)) return;
        UD.on = 1; UD.k = k; UD.r = row; UD.fy = p.y; UD.y0 = lv_obj_get_y(row);   /* layout y before any lift: get_y includes the translate */
        UD.grab = p.y + lv_obj_get_scroll_y(Q.sc) - (lv_obj_get_y(Q.foot) + UD.y0);
        lv_obj_remove_flag(Q.sc, LV_OBJ_FLAG_SCROLLABLE);
        { int fx = lv_obj_get_x(row), fyy = (int)(lv_obj_get_y(Q.foot) + UD.y0); lv_obj_set_parent(row, Q.sc); lv_obj_set_pos(row, fx, fyy); lv_obj_move_foreground(row); }   /* lifted out of the footer: it can go anywhere in the list, unclipped */
        lv_obj_set_style_bg_color(row, C(0xffffff), 0); lv_obj_set_style_bg_opa(row, 40, 0); lv_obj_set_style_opa(row, LV_OPA_COVER, 0);
        grip_grow(lv_event_get_target(e), 1);
    } else if(c == LV_EVENT_PRESSING){ if(UD.on) UD.fy = p.y; }
    else if((c == LV_EVENT_RELEASED || c == LV_EVENT_PRESS_LOST) && UD.on){
        mouse_release(M_UAGRIP, Q.sc); UD.on = 0; grip_grow(lv_event_get_target(e), 0); lv_obj_add_flag(Q.sc, LV_OBJ_FLAG_SCROLLABLE);
        int gp = Q.gap; Q.gap = 0; qv_slots();
        if(c == LV_EVENT_RELEASED && gp && A && A->ua_act){
            int pi = qv_pi(), lo = pi >= 0 ? pi + 1 : 0;
            if(A->uq_n && A->uq_n() >= 128) u2_toast_err(ERR_QUEUE_FULL, tr("Queue is full"));
            else if(ua_k_of(UD.k) >= 0 && A->ua_act(ua_k_of(UD.k), 1, gp - 1 - lo)) u2_toast(tr("Added to queue"));
            Q.dirty = 1;
        } else Q.fsig ^= 0x5a5a5a;   /* put back: the footer is rebuilt with it in place */
        UD.r = NULL; lv_obj_delete_async(row);
        qv_sync();
    }
}
static void ua_drag_tick(void){   /* the lifted suggestion follows the finger; the list scrolls when it is held near an edge */
    if(!UD.on || !UD.r || !Q.sc || !Q.foot) return;
    if(UD.fy < S(QTOP) + S(24)){ int up = (int)lv_obj_get_scroll_y(Q.sc); if(up > 0) lv_obj_scroll_by(Q.sc, 0, up < S(7) ? up : S(7), LV_ANIM_OFF); }
    else if(UD.fy > 360 - S(50)){ int dn = (int)lv_obj_get_scroll_bottom(Q.sc); if(dn > 0) lv_obj_scroll_by(Q.sc, 0, -(dn < S(7) ? dn : S(7)), LV_ANIM_OFF); }
    lv_obj_set_y(UD.r, (int)(UD.fy + lv_obj_get_scroll_y(Q.sc) - UD.grab));
    float cy = (UD.fy + lv_obj_get_scroll_y(Q.sc) - UD.grab) / 0.72f;   /* the lifted row's top, in list px */
    int g = 0;
    if(Q.n && cy + 37 < QTOP + Q.n * QPITCH + 8){ int pi = qv_pi(), lo = pi >= 0 ? pi + 1 : 0, sl = (int)lrintf((cy - QTOP) / QPITCH); if(sl < lo) sl = lo; if(sl > Q.n) sl = Q.n; g = sl + 1; }
    if(g != Q.gap){ Q.gap = g; qv_slots(); }
}
static int qfoot_sig(void){ int on = A && A->ap_on ? A->ap_on() : 0, m = A && A->ap_mode ? A->ap_mode() : 0, un = on && A && A->ua_n ? A->ua_n() : 0; int h = on * 1000003 + m * 7919 + un * 131 + Q.n * 17;
    for(int k = 0; k < un; k++) h = h * 31 + (A->ua_get ? A->ua_get(k) + 7 : 0); return h; }
static void qfoot_sync(void){
    if(!Q.sc || !D) return; int sig = qfoot_sig(); if(sig == Q.fsig && Q.foot) { return; }
    Q.fsig = sig; if(Q.foot){ lv_obj_delete(Q.foot); Q.foot = NULL; }
    int on = A && A->ap_on ? A->ap_on() : 0, m = A && A->ap_mode ? A->ap_mode() : 0, un = on && A && A->ua_n ? A->ua_n() : 0;
    if(Q.n == 0 || !A || !A->ap_on){ Q.fh_h = 0; qv_slots(); return; }
    int h = 70 + un * 78 + 10; Q.fh_h = h;
    lv_obj_t *f = R_(Q.sc, 0, 0, 500, h, 0, 0, LV_OPA_TRANSP); Q.foot = f; lv_obj_remove_flag(f, LV_OBJ_FLAG_CLICKABLE);
    R_(f, 0, 8, 500, 3, 0, u2r()->line, LV_OPA_COVER);
    static const char *nm[3] = { "AUTO", "RANDOM", "ARTIST" }; static const float cx[3] = { 14, 140, 319 }, cw[3] = { 115, 168, 168 };
    lv_obj_t *cg = f; int co = on ? LV_OPA_COVER : 70;
    for(int c = 0; c < 3; c++){
        lv_obj_t *b = R_(cg, cx[c], 22, cw[c], 40, 11, c == m ? u2r()->a2 : u2r()->surf, co); { lv_obj_t *si = skin_box(b, c == m ? "chipon" : "chipoff"); if(si) lv_obj_set_style_image_opa(si, co, 0); }
        T_(cg, tr(nm[c]), 22, 600, c == m ? (cr_(u2r()->a2, 0x101010) >= cr_(u2r()->a2, 0xffffff) ? 0x101010 : 0xffffff) : K_LIGHT, co, cx[c], 29, cw[c], 28, LV_TEXT_ALIGN_CENTER);
        if(on) hit(b, ap_chip, (void *)(intptr_t)c);
    }
    lv_obj_add_flag(f, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
    for(int k = 0; k < un; k++){
        int si = A->ua_get ? A->ua_get(k) : -1; if(!qv_ok(si)) continue; const u2_song *sg = &D->songs[si]; float y = 70 + k * 78;
        lv_obj_t *r = R_(f, 35, y, 430, 74, 3, 0, LV_OPA_TRANSP); lv_obj_add_flag(r, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_opa(ART_K(AK_SONG, r, sg->g, 12, 8, 58, 58, 5), 170, 0);
        (void)r;   /* no AUTO marker on suggestions (the dimmed row says it) */
        T_(r, sg->title, 24, 700, K_LIGHT, 170, 82, 8, 276, 30, LV_TEXT_ALIGN_LEFT);
        char sub[96]; sub_fit(sub, sizeof sub, sg->artist, sg->dur_s, 18, 500, 270);
        T_(r, sub, 18, 500, K_MUTE, 110, 82, 40, 270, 24, LV_TEXT_ALIGN_LEFT);
        hit(r, ua_tap, (void *)(intptr_t)si); swipe_attach(r, SW_UA, si);
        lv_obj_t *g = R_(r, 366, 7, 60, 60, 0, 0, LV_OPA_TRANSP);   /* the grip: drag it up into the queue */
        { lv_obj_t *gs = skin_sprite(g, "qgrip", U2W_QGRIP, S(17), S(22)); if(gs) lv_obj_set_style_opa(gs, 170, 0); else for(int bb = 0; bb < 2; bb++) R_(g, 17, 22 + bb * 14, 26, 5, 2, K_MUTE, 170); }
        lv_obj_add_flag(g, LV_OBJ_FLAG_CLICKABLE); lv_obj_clear_flag(g, LV_OBJ_FLAG_GESTURE_BUBBLE);
        void *ud = (void *)(intptr_t)si;
        lv_obj_add_event_cb(g, uagrip_ev, LV_EVENT_PRESSED, ud); lv_obj_add_event_cb(g, uagrip_ev, LV_EVENT_PRESSING, ud);
        lv_obj_add_event_cb(g, uagrip_ev, LV_EVENT_RELEASED, ud); lv_obj_add_event_cb(g, uagrip_ev, LV_EVENT_PRESS_LOST, ud);
    }
    fprintf(stderr, "u2auto foot un=%d on=%d mode=%d h=%d\n", un, on, m, h);
    Q.fh_y = Q.fh_ty; Q.fh_sy = -99999; lv_obj_set_y(f, (int)lrintf(Q.fh_y * 0.72f));
    qv_slots();
}
static void qrow_tap(lv_event_t *e);
static void qgrip_ev(lv_event_t *e);
static void grip_scale_exec(void *o, int32_t v){ lv_obj_set_style_transform_scale(o, v, 0); }
static void grip_grow(lv_obj_t *g, int on){
    lv_obj_set_style_transform_pivot_x(g, lv_obj_get_width(g) / 2, 0); lv_obj_set_style_transform_pivot_y(g, lv_obj_get_height(g) / 2, 0);
    lv_anim_delete(g, grip_scale_exec);
    lv_anim_t a; lv_anim_init(&a); lv_anim_set_var(&a, g); lv_anim_set_exec_cb(&a, grip_scale_exec);
    lv_anim_set_values(&a, lv_obj_get_style_transform_scale_x(g, 0) ? lv_obj_get_style_transform_scale_x(g, 0) : 256, on ? 380 : 256); lv_anim_set_duration(&a, on ? 160 : 180);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out); lv_anim_start(&a);
}
static void qrow_build(qe_t *e, lv_obj_t *par, int live){
    const u2_song *sg = &D->songs[e->si];
    lv_obj_t *row = R_(par, 35, 0, 430, 94, 3, 0, LV_OPA_TRANSP); e->row = row;
    { lv_obj_t *cd = R_(row, 0, 0, 430, 94, 3, 0, LV_OPA_TRANSP); if(!skin_box(cd, "qrow")) lv_obj_delete(cd); }   /* a theme's row card, behind everything on the row */
    e->on = R_(row, 0, 0, 430, 94, 3, 0, LV_OPA_TRANSP); if(!skin_box(e->on, "qrowon")){ lv_obj_delete(e->on); e->on = NULL; } else lv_obj_set_style_opa(e->on, 0, 0);   /* a theme's now-playing card: fades in over the row card, in place of the colour wash */
    e->hl = R_(row, 0, 0, 430, 94, 3, qrow_col(sg), LV_OPA_COVER); lv_obj_set_style_bg_opa(e->hl, 0, 0);
    ART_K(AK_SONG, row, sg->g, 12, 8, 78, 78, 5);
    e->dim = R_(row, 12, 8, 78, 78, 5, 0x000000, LV_OPA_COVER); lv_obj_set_style_bg_opa(e->dim, 0, 0);
    for(int d = 0; d < 3; d++){ e->dot[d] = R_(row, 38 + d * 10, 41 + (d == 0 ? 0 : d == 1 ? 4.8f : 6.9f), 6, 6, -1, K_LIGHT, LV_OPA_COVER); lv_obj_set_style_bg_opa(e->dot[d], 0, 0); }
    e->tl = T_(row, sg->title, 30, 700, 0xffffff, LV_OPA_COVER, 104, 15, 250, 36, LV_TEXT_ALIGN_LEFT); e->spl = 0;   /* the playing row's title scrolls (qe_apply); the others stay cut */
    char sub[96]; sub_fit(sub, sizeof sub, sg->artist, sg->dur_s, 22, 500, 250);
    T_(row, sub, 22, 500, K_MUTE, LV_OPA_COVER, 104, 51, 250, 28, LV_TEXT_ALIGN_LEFT);
    if(live){
        hit(row, qrow_tap, (void *)(intptr_t)e->uid); swipe_attach(row, SW_UQ, e->uid);
        lv_obj_t *g = R_(row, 366, 8, 60, 78, 0, 0, LV_OPA_TRANSP);   /* the grip: two bars */
        if(!skin_sprite(g, "qgrip", U2W_QGRIP, S(17), S(31))) for(int b = 0; b < 2; b++) R_(g, 17, 31 + b * 14, 26, 5, 2, K_MUTE, LV_OPA_COVER);   /* a theme's own handle, else two bars */
        lv_obj_add_flag(g, LV_OBJ_FLAG_CLICKABLE); lv_obj_clear_flag(g, LV_OBJ_FLAG_GESTURE_BUBBLE);
        void *ud = (void *)(intptr_t)e->uid;
        lv_obj_add_event_cb(g, qgrip_ev, LV_EVENT_PRESSED, ud); lv_obj_add_event_cb(g, qgrip_ev, LV_EVENT_PRESSING, ud);
        lv_obj_add_event_cb(g, qgrip_ev, LV_EVENT_RELEASED, ud); lv_obj_add_event_cb(g, qgrip_ev, LV_EVENT_PRESS_LOST, ud);
    }
}
static float g_qwv = 1.f;   /* how much the playing dots wave: eases to 1 while the song plays and to 0 (resting at the bottom of the wave) while it is paused */
static void qe_apply(qe_t *e, float t){   /* put the eased numbers on the objects (only what changed) */
    if(!e->row) return;
    int sy = (int)lrintf(e->y * 0.72f); if(sy != e->sy){ e->sy = sy; lv_obj_set_y(e->row, sy); }
    int sa = (int)lrintf(e->a); if(sa < 0) sa = 0; if(sa > 255) sa = 255;
    if(sa != e->sa){ e->sa = sa; lv_obj_set_style_opa(e->row, sa, 0); }
    int tx = (int)lrintf(e->tx); if(tx != e->stx){ e->stx = tx; lv_obj_set_style_translate_x(e->row, tx, 0); }
    int m = (int)lrintf(e->mk * 255);
    if(m != e->sm){ e->sm = m; if(e->on) lv_obj_set_style_opa(e->on, m, 0); else lv_obj_set_style_bg_opa(e->hl, m, 0); lv_obj_set_style_bg_opa(e->dim, (int)lrintf(e->mk * 153), 0); for(int d = 0; d < 3; d++) lv_obj_set_style_bg_opa(e->dot[d], m, 0); }
    { int pl = m > 200; if(e->tl && pl != e->spl){ e->spl = pl; lv_label_set_long_mode(e->tl, pl ? LV_LABEL_LONG_SCROLL : LV_LABEL_LONG_DOT); } }   /* only the song that is playing: scrolling every row would be noise */
    for(int d = 0; d < 3; d++){
        if(m){ float bob = (g_qwv * sinf(t * 6.f + d * 1.3f) + (1.f - g_qwv)) * 3.f; { float off = d == 0 ? 0 : d == 1 ? 4.8f : 6.9f; off = off * g_qwv + 6.9f * (1.f - g_qwv); lv_obj_set_y(e->dot[d], S(41 + off + bob)); }   /* paused: all three on one line, at the bottom */ } }
}
static void qpanel_watch(void);
static void qpins_update(void);
static void qv_tick(lv_timer_t *tm){
    (void)tm; if(!Q.root) return; qpanel_watch(); qpins_update();
    static uint32_t last; uint32_t now = lv_tick_get(); float dt = (now - last) / 1000.f; if(dt <= 0 || dt > .1f) dt = .016f; last = now; float t = now / 1000.f;
    if(Q.drag >= 0 && Q.drag < Q.n){   /* the lifted row follows the finger (and the list scrolls when it is held near an edge) */
        if(Q.fy < S(QTOP) + S(40)){ int up = (int)lv_obj_get_scroll_y(Q.sc); if(up > 0) lv_obj_scroll_by(Q.sc, 0, up < S(7) ? up : S(7), LV_ANIM_OFF); }
        else if(Q.fy > 360 - S(50)){ int dn = (int)lv_obj_get_scroll_bottom(Q.sc); if(dn > 0) lv_obj_scroll_by(Q.sc, 0, -(dn < S(7) ? dn : S(7)), LV_ANIM_OFF); }
        float cy = (Q.fy + lv_obj_get_scroll_y(Q.sc)) / 0.72f - Q.grab;
        float lo = QTOP, hi = QTOP + (Q.n - 1) * QPITCH; if(cy < lo) cy = lo; if(cy > hi) cy = hi;
        Q.e[Q.drag].y = cy;
        int slot = (int)lrintf((cy - QTOP) / QPITCH); if(slot < 0) slot = 0; if(slot > Q.n - 1) slot = Q.n - 1;
        if(slot != Q.drag){ qe_t m = Q.e[Q.drag];
            if(slot > Q.drag) memmove(&Q.e[Q.drag], &Q.e[Q.drag + 1], (slot - Q.drag) * sizeof(qe_t)); else memmove(&Q.e[slot + 1], &Q.e[slot], (Q.drag - slot) * sizeof(qe_t));
            Q.e[slot] = m; Q.drag = slot; qv_slots(); }
    }
    float ky = 1.f - expf(-11.f * dt), ka = 1.f - expf(-14.f * dt), km = 1.f - expf(-9.f * dt);
    { float wt = D && D->playing ? 1.f : 0.f; g_qwv += (wt - g_qwv) * (1.f - expf(-7.f * dt)); if(fabsf(wt - g_qwv) < .004f) g_qwv = wt; }
    for(int i = 0; i < Q.n; i++){ qe_t *e = &Q.e[i];
        if(i != Q.drag){ float d = e->ty - e->y; e->y += fabsf(d) < .3f ? d : d * ky; }
        float da = e->ta - e->a; e->a += fabsf(da) < 1.f ? da : da * ka;
        float tm2 = e->play ? 1.f : 0.f, dm = tm2 - e->mk; e->mk += fabsf(dm) < .02f ? dm : dm * km;
        qe_apply(e, t);
    }
    if(Q.foot){ float d = Q.fh_ty - Q.fh_y; Q.fh_y += fabsf(d) < .3f ? d : d * ky; int sy = (int)lrintf(Q.fh_y * 0.72f); if(sy != Q.fh_sy){ Q.fh_sy = sy; lv_obj_set_y(Q.foot, sy); } }
    ua_drag_tick();   /* after the footer has moved, so the lifted row is placed against where the footer really is */
    for(int i = 0; i < Q.nd; ){ qe_t *e = &Q.dying[i];   /* removed rows leave to the left, fading */
        e->tx += (-S(260) - e->tx) * (1.f - expf(-9.f * dt)); e->a += (0 - e->a) * (1.f - expf(-14.f * dt));
        if(e->a < 6){ if(e->row) lv_obj_delete(e->row); Q.dying[i] = Q.dying[--Q.nd]; continue; }
        if(e->row){ lv_obj_set_style_translate_x(e->row, (int)lrintf(e->tx), 0); lv_obj_set_style_opa(e->row, (int)lrintf(e->a), 0); }
        i++; }
    if(Q.dirty && Q.drag < 0 && !g_sw.on){ Q.dirty = 0; qv_sync(); }
    if((Q.tickn == 40 || Q.tickn == 160) && !UD.on){ Q.fsig ^= 0x3c3c3c; Q.dirty = 1; }   /* just after opening (a restart: the library and the player are still settling) the footer is built again from scratch */
    if(++Q.tickn % 30 == 0 && Q.drag < 0 && !g_sw.on) qv_sync();   /* the player may have moved on by itself */
}

static void qv_destroy(void){ if(Q.tm) lv_timer_delete(Q.tm); memset(&Q, 0, sizeof Q); Q.drag = -1; }
static void qv_root_del(lv_event_t *e){ if(Q.root == lv_event_get_target_obj(e)) qv_destroy(); }
static int qv_idx(int uid){ for(int i = 0; i < Q.n; i++) if(Q.e[i].uid == uid) return i; return -1; }
static void qv_die(qe_t *e){ if(Q.nd < 16 && e->row){ e->tx = (float)lv_obj_get_style_translate_x(e->row, 0); Q.dying[Q.nd++] = *e; } else if(e->row) lv_obj_delete(e->row); }
/* follow the player's lists: the same rows stay, new songs ease in, gone songs leave, the playing mark fades to its new row */
static void qv_sync_rows(void){
    if(!Q.root || !D) return;
    if(Q.drag >= 0 || g_sw.on){ Q.dirty = 1; return; }
    int si[QMAX], pi; uint32_t key[QMAX]; int n = qv_seq(si, key, &pi);
    int same = n == Q.n; for(int i = 0; same && i < n; i++) if(Q.e[i].key != key[i]) same = 0;
    if(same){ if(qv_pi() != pi){ for(int i = 0; i < n; i++) Q.e[i].play = (i == pi); qv_head(); } return; }
    static qe_t old[QMAX], ne[QMAX]; static int used[QMAX];
    int on = Q.n; memcpy(old, Q.e, on * sizeof(qe_t)); memset(used, 0, sizeof used);
    int hint = 0;
    for(int j = 0; j < n; j++){
        int k = -1; for(int t = 0; t < on; t++){ int i = (hint + t) % on; if(!used[i] && old[i].key == key[j]){ k = i; break; } }
        if(k >= 0){ used[k] = 1; hint = k + 1; ne[j] = old[k]; }
        else { memset(&ne[j], 0, sizeof ne[j]); ne[j].key = key[j]; ne[j].si = si[j]; ne[j].uid = ++Q.uid; ne[j].sy = -99999; ne[j].sa = -1; ne[j].sm = -1; ne[j].stx = 0;
               qrow_build(&ne[j], Q.sc, 1); ne[j].y = QTOP + j * QPITCH + (g_qfresh ? 0 : 40); ne[j].a = g_qfresh ? 255 : 0; if(j == pi && g_qfresh) ne[j].mk = 1; }
        ne[j].play = (j == pi); ne[j].ta = 255;
    }
    for(int i = 0; i < on; i++) if(!used[i]) qv_die(&old[i]);
    memcpy(Q.e, ne, n * sizeof(qe_t)); Q.n = n; qv_slots(); qv_head();
}
static void qv_sync(void){ if(UD.on){ Q.dirty = 1; return; } qv_sync_rows(); qfoot_sync(); }
/* tapping a row: it becomes the playing one; nothing else moves (the mark just fades across) */
static void qrow_tap(lv_event_t *e){
    int i = qv_idx((int)(intptr_t)lv_event_get_user_data(e)); if(i < 0 || !A || !A->ql_tap) return;
    if(!Q.e[i].play){ for(int j = 0; j < Q.n; j++) Q.e[j].play = (j == i); qv_head(); }
    A->ql_tap(i);
}
/* drag by the grip: the row follows the finger, the others glide out of its way (one easing, in the timer); on release it settles from where it is */
static void qgrip_ev(lv_event_t *e){
    lv_event_code_t c = lv_event_get_code(e); lv_indev_t *in = lv_indev_active(); if(!in) return;
    lv_point_t p; lv_indev_get_point(in, &p); int i = qv_idx((int)(intptr_t)lv_event_get_user_data(e));
    if(c == LV_EVENT_PRESSED){
        if(i < 0 || !mouse_claim(M_GRIP, Q.sc)) return;
        Q.drag = i; Q.dk0 = i; Q.fy = p.y; Q.grab = (p.y + lv_obj_get_scroll_y(Q.sc)) / 0.72f - Q.e[i].y;
        lv_obj_remove_flag(Q.sc, LV_OBJ_FLAG_SCROLLABLE); lv_obj_move_foreground(Q.e[i].row);
        lv_obj_set_style_bg_color(Q.e[i].row, C(0xffffff), 0); lv_obj_set_style_bg_opa(Q.e[i].row, 40, 0);
        grip_grow(lv_event_get_target(e), 1);
    } else if(c == LV_EVENT_PRESSING){ if(Q.drag >= 0) Q.fy = p.y; }
    else if((c == LV_EVENT_RELEASED || c == LV_EVENT_PRESS_LOST) && Q.drag >= 0){
        mouse_release(M_GRIP, Q.sc); int to = Q.drag, from = Q.dk0; Q.drag = -1; grip_grow(lv_event_get_target(e), 0);
        lv_obj_add_flag(Q.sc, LV_OBJ_FLAG_SCROLLABLE); lv_obj_set_style_bg_opa(Q.e[to].row, 0, 0); qv_slots();
        if(to != from && A && A->ql_move) A->ql_move(from, to);
        qv_head();
    }
}
/* swipe right: a COPY of the song goes right under the playing one (any row, the playing one too); swipe left: the row leaves the queue */
static void qv_swipe(int uid, int right){
    int i = qv_idx(uid); if(i < 0 || !A) return;
    if(right){
        if(!A->ql_copy_next || Q.n >= QMAX - 1 || (A->uq_n && A->uq_n() >= 128)){ u2_toast_err(ERR_QUEUE_FULL, tr("Queue is full")); return; }
        A->ql_copy_next(i);
        if(qv_pi() < 0){ Q.dirty = 1; return; }   /* nothing was playing: the song just started; the view follows the lists */
        int pi = qv_pi(), at = pi >= 0 ? pi + 1 : (A->uh_n ? A->uh_n() : 0); if(at > Q.n) at = Q.n;
        memmove(&Q.e[at + 1], &Q.e[at], (Q.n - at) * sizeof(qe_t));
        qe_t *c = &Q.e[at]; memset(c, 0, sizeof *c); c->key = Q.e[i < at ? i : i + 1].key; c->si = Q.e[i < at ? i : i + 1].si; c->uid = ++Q.uid; c->sy = -99999; c->sa = -1; c->sm = -1;
        qrow_build(c, Q.sc, 1); c->y = QTOP + at * QPITCH + 30; c->a = 0; c->ta = 255; Q.n++;
        qv_slots(); qv_head(); u2_toast(tr("Playing next"));
    } else {
        if(!A->ql_remove) return;
        if(Q.e[i].play){ A->ql_remove(i); Q.dirty = 1; u2_toast(tr("Skipped")); return; }   /* the playing song goes: the next one starts, nothing is filed behind it */
        A->ql_remove(i);
        i = qv_idx(uid);   /* removing can already have re-synced the view (the row is gone from it): look the row up again, never trust the old index */
        if(i < 0){ Q.dirty = 1; u2_toast(tr("Removed from queue")); return; }
        qe_t d = Q.e[i]; lv_anim_delete(d.row, sw_tx_exec); if(Q.n - i - 1 > 0) memmove(&Q.e[i], &Q.e[i + 1], (Q.n - i - 1) * sizeof(qe_t)); Q.n--;
        qv_die(&d); qv_slots(); qv_head(); u2_toast(tr("Removed from queue"));
    }
}
static void queue_scroll(lv_event_t *e){   /* pulled down past the top and let go: close (the prototype's drag-down-to-dismiss) */
    lv_obj_t *c = lv_event_get_target_obj(e); lv_event_code_t k = lv_event_get_code(e);
    if(k == LV_EVENT_SCROLL || k == LV_EVENT_SCROLL_BEGIN) g_qscr_t = lv_tick_get();
    if(k == LV_EVENT_SCROLL_BEGIN){ g_qmin = 0; mouse_claim(M_QSCROLL, c); }
    else if(k == LV_EVENT_SCROLL){ int y = (int)lv_obj_get_scroll_y(c); if(y < g_qmin) g_qmin = y; }
    else if(k == LV_EVENT_SCROLL_END){ int m = g_qmin; g_qmin = 0; int mine = mouse_mine(M_QSCROLL, c); mouse_release(M_QSCROLL, c); if(m < -S(60) && (mine || mouse_free())) u2_queue_close(); }
}
static void queue_gesture(lv_event_t *e){
    lv_obj_t *c = lv_event_get_target_obj(e); lv_indev_t *in = lv_indev_active(); if(!in) return;
    if(lv_indev_get_gesture_dir(in) == LV_DIR_BOTTOM && lv_obj_get_scroll_y(c) <= 0 && Q.drag < 0 && !g_sw.on && (mouse_free() || g_ms.who == M_QSCROLL)) u2_queue_close();
}
/* ---- pins: a stem standing on the scroll arc with a head on its end. The head is what changes: 0 = a circle with a letter, 1 = a horizontal bar, 2 = a circle with a play triangle.
 * pin_place(p, angle, k): angle in degrees from 3 o'clock (down is +), k 1 = full stem, 0 = just the head sunk into the arc. ---- */
typedef struct { lv_obj_t *c, *stem, *head, *lab; int kind, hw, hh; } pin_t;
static void pin_make(pin_t *p, lv_obj_t *parent, int kind, const char *letter){
    memset(p, 0, sizeof *p); p->kind = kind;
    p->c = lv_obj_create(parent); lv_obj_remove_style_all(p->c); lv_obj_set_size(p->c, S(500), S(500)); lv_obj_set_pos(p->c, 0, 0); lv_obj_remove_flag(p->c, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    p->stem = R_(p->c, 0, 0, 30, 3, 0, 0xa0a0a0, LV_OPA_COVER); lv_obj_remove_flag(p->stem, LV_OBJ_FLAG_CLICKABLE);
    if(kind == 1){ p->hw = S(30); p->hh = S(8); p->head = R_(p->c, 0, 0, 30, 8, 2, K_LIGHT, LV_OPA_COVER); }
    else { p->hw = p->hh = S(28); p->head = R_(p->c, 0, 0, 28, 28, 14, K_LIGHT, LV_OPA_COVER);
        if(kind == 0 && letter) p->lab = T_(p->head, letter, 14, 700, K_INK, LV_OPA_COVER, 0, 0, 22, 22, LV_TEXT_ALIGN_CENTER);
        else if(kind == 2) IC_(p->head, "play", 14, 5.6f, 4.2f, K_INK); }
    lv_obj_remove_flag(p->head, LV_OBJ_FLAG_CLICKABLE);
}
static void pin_place(pin_t *p, float a, float k){
    if(!p->c) return; int cx = S(250), rout = S(230), rin = rout - (int)lrintf((S(230) - S(206)) * k), len = rout - rin, h = S(3); if(len < 1) len = 1; float x, y;
    lv_obj_set_size(p->stem, len, h); lv_obj_set_pos(p->stem, cx + rin, cx - h / 2); lv_obj_set_style_transform_pivot_x(p->stem, -rin, 0); lv_obj_set_style_transform_pivot_y(p->stem, h / 2, 0); lv_obj_set_style_transform_rotation(p->stem, (int)lrintf(a * 10.f), 0);
    rg_pt(a, 230.f - 32.f * k, &x, &y); lv_obj_set_pos(p->head, S(x) - p->hw / 2, S(y) - p->hh / 2);
}
/* the queue's two standing pins: where the song playing now is, and where the queue ends and autoplay begins */
static pin_t g_qpn, g_qpe; static gsb_t *g_qpg;
static void qpins_update(void){
    if(!g_qpg || !Q.sc || !lv_obj_is_valid(Q.sc) || !g_qpn.c || !lv_obj_is_valid(g_qpn.c)) return;
    int mx = (int)lv_obj_get_scroll_bottom(Q.sc) + (int)lv_obj_get_scroll_y(Q.sc); int pi = qv_pi(), ap = A && A->ap_on && A->ap_on() && Q.n > 0;
    int show = mx > 2 && Q.n > 0; float L = g_qpg->sb.tl > 0 ? g_qpg->sb.tl : 12.f;
    float ang[2] = { 0, 0 }; int on2[2];
    for(int k = 0; k < 2; k++){ int idx = k ? Q.n : pi; on2[k] = show && g_qpg->sb.hold && (k ? ap : pi >= 0);   /* the pins show only while the thumb is held */
        float fr = S((idx - 1) * QPITCH) / (float)mx; if(idx <= 1) fr = 0; if(fr > 1) fr = 1; ang[k] = -28.f + (56.f - L) * fr + L / 2; }
    if(on2[0] && on2[1] && fabsf(ang[0] - ang[1]) < 4.5f) on2[1] = 0;   /* the queue-end pin hides when the playing pin sits on it */
    for(int k = 0; k < 2; k++){ pin_t *p = k ? &g_qpe : &g_qpn;
        if(!on2[k]){ lv_obj_add_flag(p->c, LV_OBJ_FLAG_HIDDEN); continue; } lv_obj_remove_flag(p->c, LV_OBJ_FLAG_HIDDEN); pin_place(p, ang[k], 1.f); }
}
static void qv_build(lv_obj_t *root){
    if(Q.root) qv_destroy();
    Q.drag = -1;
    if(!D){ root_bg(root, K_BG); return; }
    Q.root = root;
    lv_obj_t *sc = scroller(root, 0, 500, LV_DIR_VER); Q.sc = sc; g_qpg = g_gsb_last && g_gsb_last->sc == sc ? g_gsb_last : NULL;
    lv_obj_add_event_cb(sc, queue_scroll, LV_EVENT_ALL, NULL); lv_obj_add_event_cb(sc, queue_gesture, LV_EVENT_GESTURE, NULL);
    Q.spacer = R_(sc, 0, QTOP + 90, 4, 4, 0, 0, LV_OPA_TRANSP);
    lv_obj_t *h = lv_obj_create(root); lv_obj_remove_style_all(h); lv_obj_set_pos(h, 0, 0); lv_obj_set_size(h, 360, 360); lv_obj_remove_flag(h, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE); Q.hdr = h;
    lv_obj_add_event_cb(root, qv_root_del, LV_EVENT_DELETE, NULL);
    pin_make(&g_qpn, root, 2, NULL); pin_make(&g_qpe, root, 1, NULL);
    if(g_qpg){ if(g_qpg->sb.thm) lv_obj_move_foreground(g_qpg->sb.thm); if(g_qpg->sb.bub) lv_obj_move_foreground(g_qpg->sb.bub); }   /* the thumb rides over the pins */
    g_qfresh = 1; qv_sync(); g_qfresh = 0;
    if(Q.n == 0) qv_head();
    int pi = qv_pi(); lv_obj_update_layout(sc);
    if(pi > 1) lv_obj_scroll_to_y(sc, S((pi - 1) * QPITCH), LV_ANIM_OFF);   /* the playing row second from the top, the song before it above; the rest of the played ones are a scroll up */
    for(int i = 0; i < Q.n; i++){ Q.e[i].y = Q.e[i].ty; qe_apply(&Q.e[i], 0); }
    Q.tm = lv_timer_create(qv_tick, 16, NULL);
    fprintf(stderr, "u2queue open n=%d un=%d ap=%d\n", Q.n, A && A->ua_n ? A->ua_n() : -1, A && A->ap_on ? A->ap_on() : -1); fflush(stderr);
}
/* a still picture of the same queue (the pull-up preview): no events, no timer */
static void qv_static(lv_obj_t *root){
    if(!D){ root_bg(root, K_BG); return; }
    int si[QMAX], pi; uint32_t key[QMAX]; int n = qv_seq(si, key, &pi);
    const u2_song *ps = pi >= 0 ? &D->songs[si[pi]] : (n ? &D->songs[si[0]] : NULL); u2_roles tq; roles_of(ps ? ps->g : NULL, &tq); uint32_t tint = tq.bg;
    root_bg(root, tint);
    float off = pi > 1 ? (pi - 1) * QPITCH : 0;
    for(int i = 0; i < n; i++){ float y = QTOP + i * QPITCH - off; if(y < -QPITCH || y > 560) continue;
        qe_t t; memset(&t, 0, sizeof t); t.si = si[i]; qrow_build(&t, root, 0); lv_obj_set_y(t.row, S(y));
        if(i == pi){ lv_obj_set_style_bg_opa(t.hl, 255, 0); lv_obj_set_style_bg_opa(t.dim, 153, 0); for(int d = 0; d < 3; d++) lv_obj_set_style_bg_opa(t.dot[d], 255, 0); } }
    lv_obj_t *h = lv_obj_create(root); lv_obj_remove_style_all(h); lv_obj_set_pos(h, 0, 0); lv_obj_set_size(h, 360, 360); lv_obj_remove_flag(h, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    qhdr_fill(h, tint, n, pi >= 0 ? ps : NULL, pi + 1, 0);
}
static void queue_fill_fwd(lv_obj_t *r){ qv_static(r); }

/* ---- the queue as an overlay ---------------------------------------------------------------------------------------------------
 * One panel on the top layer: it slides up over whatever screen is showing, swallows every touch while it is there, follows a finger pulling it
 * down, and slides away. It is not a screen: nothing is switched, and the screen underneath keeps running. */
static int g_qstrip; static lv_obj_t *g_qpanel; static int g_qopen, g_qtop0, g_qdrag, g_qdy; static uint32_t g_qpress_t;
static void qpanel_gone(lv_event_t *e){ if(g_qpanel == lv_event_get_target(e)){ g_qpanel = NULL; g_qopen = 0; g_qdrag = 0; } }
static void qty_exec(void *o, int32_t v){ lv_obj_set_style_translate_y((lv_obj_t *)o, v, 0); }
static void qtx_exec(void *o, int32_t v){ lv_obj_set_style_translate_x((lv_obj_t *)o, v, 0); }
static int g_qsx, g_qhx, g_qhdx;   /* a slide in from the left edge: the sheet follows the finger sideways and goes (like Back) */
static void qxanim(int from, int to, int ms, lv_anim_completed_cb_t done){
    if(!g_qpanel) return; lv_anim_delete(g_qpanel, qtx_exec);
    lv_anim_t a; lv_anim_init(&a); lv_anim_set_var(&a, g_qpanel); lv_anim_set_exec_cb(&a, qtx_exec); lv_anim_set_values(&a, from, to);
    lv_anim_set_duration(&a, ms); lv_anim_set_path_cb(&a, lv_anim_path_ease_out); if(done) lv_anim_set_completed_cb(&a, done); lv_anim_start(&a);
}
static void qclose_done(lv_anim_t *a){ if(a->var) lv_obj_delete_async((lv_obj_t *)a->var); }
static void qanim(int from, int to, int ms, lv_anim_path_cb_t path, lv_anim_completed_cb_t done){
    if(!g_qpanel) return; lv_anim_delete(g_qpanel, qty_exec);
    lv_anim_t a; lv_anim_init(&a); lv_anim_set_var(&a, g_qpanel); lv_anim_set_exec_cb(&a, qty_exec); lv_anim_set_values(&a, from, to);
    lv_anim_set_duration(&a, ms); lv_anim_set_path_cb(&a, path); if(done) lv_anim_set_completed_cb(&a, done); lv_anim_start(&a);
}
static void queue_open(int instant){
    if(g_u2_queue_instant){ instant = 1; g_u2_queue_instant = 0; }   /* a pull-up already raised it by hand */
    if(g_qopen || !D) return;
    lv_obj_t *p = lv_obj_create(lv_layer_top()); lv_obj_remove_style_all(p);
    lv_obj_set_size(p, 360, 360); lv_obj_set_pos(p, 0, 0); lv_obj_clear_flag(p, LV_OBJ_FLAG_SCROLLABLE); lv_obj_add_flag(p, LV_OBJ_FLAG_CLICKABLE);
    g_qpanel = p; g_qopen = 1; g_qdrag = 0; g_qdy = 0; g_qtop0 = 0;
    g_shdown = g_sdown = 0; g_seeking = 0; g_spend = 0; g_hold = 0; if(g_npull) pull_cleanup();   /* the overlay takes over every touch: a half-finished Now Playing gesture is over */
    lv_obj_add_event_cb(p, qpanel_gone, LV_EVENT_DELETE, NULL);
    qv_build(p);
    if(!instant){ lv_obj_set_style_translate_y(p, 360, 0); qanim(360, 0, 300, lv_anim_path_ease_out, NULL); }
}
void u2_queue_open(void){ u2_hint_mark(H_UP); queue_open(0); }
void u2_queue_open_instant(void){ u2_hint_mark(H_UP); queue_open(1); }
void u2_queue_close(void){
    if(!g_qopen || !g_qpanel) return; g_qopen = 0; g_qdrag = 0;
    qanim(lv_obj_get_style_translate_y(g_qpanel, 0), 360, 240, lv_anim_path_ease_in, qclose_done);
}
void u2_queue_close_now(void){ if(g_qpanel){ lv_anim_delete(g_qpanel, qty_exec); lv_obj_delete(g_qpanel); } g_qopen = 0; g_qdrag = 0; }
int u2_queue_active(void){ return g_qopen; }
int u2_np_scrubbing(void){ return g_seeking || g_hold; }   /* a ring scrub / hold-adjust owns the finger: no edge crescent follows it */
void u2_queue_refresh(void){ if(g_qopen) qv_sync(); }
/* main.c feeds the raw touch while the overlay is up */
void u2_queue_touch_begin(int sx, int sy){
    if(!g_qopen) return;
    g_qpress_t = lv_tick_get(); g_qdrag = 0; g_qdy = 0; g_qsx = sx; g_qhx = 0; g_qhdx = 0;
    g_qstrip = sy < S(70);   /* the title strip always pulls the whole sheet, wherever the list is scrolled to */
    g_qtop0 = Q.sc && (lv_obj_get_scroll_y(Q.sc) <= 2 || g_qstrip) && sx < S(401) && Q.drag < 0;   /* the reorder grips (x 401..461 css) keep their own drag */
    if(g_qstrip && Q.sc) lv_obj_remove_flag(Q.sc, LV_OBJ_FLAG_SCROLLABLE);
}
void u2_queue_touch_move(int dy, int adx, int ady, int dx){
    if(!g_qopen || !g_qpanel) return;
    if(!g_qhx && !g_qdrag && g_qsx < S(40) && dx > 10 && adx > ady * 3 / 2){ g_qhx = 1; lv_anim_delete(g_qpanel, qtx_exec); if(Q.sc) lv_obj_remove_flag(Q.sc, LV_OBJ_FLAG_SCROLLABLE); }
    if(g_qhx){ g_qhdx = dx < 0 ? 0 : dx; lv_obj_set_style_translate_x(g_qpanel, g_qhdx, 0); return; }
    if(!g_qtop0) return;
    if(!g_qdrag){ if(dy > 8 && ady > adx * 1.2f && g_qscr_t < g_qpress_t){ g_qdrag = 1; lv_anim_delete(g_qpanel, qty_exec); } else return; }
    g_qdy = dy - 10; if(g_qdy < 0) g_qdy = 0; lv_obj_set_style_translate_y(g_qpanel, g_qdy, 0);
}
/* whatever happened, an open panel ends up flush with the screen (a finger landing mid-slide must never strand it halfway) */
static void settle(void){
    if(!g_qopen || !g_qpanel || lv_anim_get(g_qpanel, qty_exec)) return;
    int ty = lv_obj_get_style_translate_y(g_qpanel, 0); if(ty != 0) qanim(ty, 0, 200, lv_anim_path_ease_out, NULL);
}
/* a sheet left part-way with no finger on it and nothing moving it (its release went missing, or its slide was cut short) is put flush, or closed if it was mostly gone */
static void qpanel_watch(void){
    static uint32_t since;
    if(!g_qopen || !g_qpanel || lv_anim_get(g_qpanel, qty_exec)){ since = 0; return; }
    lv_indev_t *in = lv_indev_get_next(NULL); if(in && lv_indev_get_state(in) == LV_INDEV_STATE_PRESSED){ since = 0; return; }
    int ty = lv_obj_get_style_translate_y(g_qpanel, 0), tx = lv_obj_get_style_translate_x(g_qpanel, 0);
    if(tx != 0 && !lv_anim_get(g_qpanel, qtx_exec) && !g_qhx){ qxanim(tx, 0, 200, NULL); return; }
    if(ty == 0){ since = 0; return; }
    if(!since){ since = lv_tick_get(); return; }
    if(lv_tick_get() - since < 250) return;
    since = 0; g_qdrag = 0; g_qdy = 0;
    if(ty > 180) u2_queue_close(); else qanim(ty, 0, 200, lv_anim_path_ease_out, NULL);
}
void u2_queue_touch_end(int dy, int dt){
    if(!g_qopen) return;
    if(g_qhx){
        g_qhx = 0; if(Q.sc) lv_obj_add_flag(Q.sc, LV_OBJ_FLAG_SCROLLABLE);
        if(g_qhdx > 70 || (dt < 350 && g_qhdx > 40)){ g_qopen = 0; g_qdrag = 0; qxanim(g_qhdx, 360, 200, qclose_done); } else qxanim(g_qhdx, 0, 200, NULL);
        g_qhdx = 0; return;
    }
    if(g_qstrip && Q.sc){ lv_obj_add_flag(Q.sc, LV_OBJ_FLAG_SCROLLABLE); g_qstrip = 0; }
    if(g_qdrag){ int close = g_qdy > 90 || (dt < 350 && dy > 50); g_qdrag = 0; if(close) u2_queue_close(); else qanim(g_qdy, 0, 220, lv_anim_path_ease_out, NULL); }
    g_qdy = 0;
    settle();
}
void u2_queue_create(lv_obj_t *root){ qv_build(root); }

/* ---- album + artist pages ------------------------------------------------------------------------------------ */
static int g_alb = -1; static lv_obj_t *g_alroot, *g_alveil;
static void alveil_del(lv_event_t *e){ if(g_alveil == lv_event_get_target(e)) g_alveil = NULL; }
static void artist_of_album(int ai){
    if(!D || ai < 0 || ai >= D->n_albums || !A || !A->open_artist) return;
    { int ai_ = art_for_credit(D->albums[ai].artist); if(ai_ >= 0){ A->open_artist(ai_); return; } }
}
static void alb_play(lv_event_t *e){ (void)e; if(A && A->play_album && g_alb >= 0) A->play_album(g_alb, 0); }
static void alb_shuf(lv_event_t *e){ (void)e; if(A && A->play_album && g_alb >= 0){ A->play_album(g_alb, 1); u2_toast(tr("Shuffling")); } }
static void alb_artist(lv_event_t *e){ (void)e; u2_hint_mark(H_CHA); artist_of_album(g_alb); }
static void alsheet_close(lv_event_t *e){ if(lv_event_get_target(e) != g_alveil || !g_alveil) return; lv_obj_t *v = g_alveil; g_alveil = NULL; lv_obj_delete_async(v); }
static void alsheet_do(lv_event_t *e){
    int k = (int)(intptr_t)lv_event_get_user_data(e); int ai = g_alb;
    veil_out(&g_alveil);
    if(k == 0 && A && A->qnext_album){ A->qnext_album(ai); u2_toast(D && D->now < 0 ? tr("Playing album") : tr("Playing next")); }
    else if(k == 1 && A && A->qadd_album){ A->qadd_album(ai); u2_toast(D && D->now < 0 ? tr("Playing album") : tr("Album added to queue")); }
    else if(k == 2) artist_of_album(ai);
}
/* hold an album (or single) tile on an artist page: the same overlay as a song's three dots; "Go to genre" in place of the artist (you are already there) */
static int g_hm_alb = -1;
static void hm_do(lv_event_t *e){
    int k = (int)(intptr_t)lv_event_get_user_data(e), ai = g_hm_alb; veil_out(&g_alveil);
    if(ai < 0 || !D || ai >= D->n_albums) return;
    if(k == 0 && A && A->qnext_album){ A->qnext_album(ai); u2_toast(D->now < 0 ? tr("Playing album") : tr("Playing next")); }
    else if(k == 1 && A && A->qadd_album){ A->qadd_album(ai); u2_toast(D->now < 0 ? tr("Playing album") : tr("Album added to queue")); }
    else if(k == 2 && A && A->open_genre){ const char *gn = D->albums[ai].genre; if(gn && gn[0]) for(int i = 0; i < D->n_genres; i++) if(D->genres[i] && !strcmp(D->genres[i], gn)){ A->open_genre(i); return; } u2_toast_err(ERR_NO_GENRE, tr("No genre")); }
}
static void album_hold(lv_event_t *e){
    lv_obj_t *t = lv_event_get_current_target(e); int ai = (int)(intptr_t)lv_event_get_user_data(e); lv_obj_t *par = lv_obj_get_screen(t);
    if(!par || !D || ai < 0 || ai >= D->n_albums || g_alveil) return;
    g_hm_alb = ai;
    lv_obj_t *v = lv_obj_create(par); lv_obj_remove_style_all(v); g_alveil = v; lv_obj_add_event_cb(v, alveil_del, LV_EVENT_DELETE, NULL);
    lv_obj_set_size(v, 360, 360); lv_obj_set_pos(v, 0, 0); lv_obj_set_style_bg_color(v, C(u2r()->bg), 0); lv_obj_set_style_bg_opa(v, 232, 0);
    lv_obj_clear_flag(v, LV_OBJ_FLAG_SCROLLABLE); lv_obj_add_flag(v, LV_OBJ_FLAG_CLICKABLE); lv_obj_clear_flag(v, LV_OBJ_FLAG_GESTURE_BUBBLE);
    char up[64]; const char *tt = D->albums[ai].name; int k = 0; for(; tt[k] && k < 63; k++) up[k] = (tt[k] >= 'a' && tt[k] <= 'z') ? tt[k] - 32 : tt[k]; up[k] = 0;
    T_(v, up, 19, 600, K_MUTE, LV_OPA_COVER, 60, 78, 380, 26, LV_TEXT_ALIGN_CENTER);
    static const char *L[3] = { "Play next", "Add to queue", "Go to genre" };
    for(int i = 0; i < 3; i++){
        lv_obj_t *p = R_(v, 100, 138 + i * 62, 300, 56, 16, K_PILL, LV_OPA_COVER);
        T_(p, tr(L[i]), 23, 600, K_LIGHT, LV_OPA_COVER, 0, 13, 300, 28, LV_TEXT_ALIGN_CENTER);
        hit(p, hm_do, (void *)(intptr_t)i); mpill_in(p, i);
    }
    hit(v, alsheet_close, NULL);
}
static void alb_menu(lv_event_t *e){
    (void)e; if(!g_alroot || g_alveil || g_alb < 0) return;
    lv_obj_t *v = lv_obj_create(g_alroot); lv_obj_remove_style_all(v); g_alveil = v; lv_obj_add_event_cb(v, alveil_del, LV_EVENT_DELETE, NULL);
    lv_obj_set_size(v, 360, 360); lv_obj_set_pos(v, 0, 0); lv_obj_set_style_bg_color(v, C(u2r()->bg), 0); lv_obj_set_style_bg_opa(v, 232, 0);
    lv_obj_clear_flag(v, LV_OBJ_FLAG_SCROLLABLE); lv_obj_add_flag(v, LV_OBJ_FLAG_CLICKABLE); lv_obj_clear_flag(v, LV_OBJ_FLAG_GESTURE_BUBBLE);
    char up[64]; const char *t = D->albums[g_alb].name; int k = 0; for(; t[k] && k < 63; k++) up[k] = (t[k] >= 'a' && t[k] <= 'z') ? t[k] - 32 : t[k]; up[k] = 0;
    T_(v, up, 19, 600, K_MUTE, LV_OPA_COVER, 60, 78, 380, 26, LV_TEXT_ALIGN_CENTER);
    static const char *L[3] = { "Play next", "Add to queue", "Go to artist" };
    for(int i = 0; i < 3; i++){
        lv_obj_t *p = R_(v, 100, 138 + i * 62, 300, 56, 16, K_PILL, LV_OPA_COVER);
        T_(p, tr(L[i]), 23, 600, K_LIGHT, LV_OPA_COVER, 0, 13, 300, 28, LV_TEXT_ALIGN_CENTER);
        hit(p, alsheet_do, (void *)(intptr_t)i); mpill_in(p, i);
    }
    hit(v, alsheet_close, NULL);
}
static uint32_t g_pb_bg, g_pb_ink;   /* the album page's buttons are the chip tone; the artist page's are the white of the artist's name */
static void pbtn(lv_obj_t *p, float x, float y, float w, const char *ic, int px, float ix, float iy, lv_event_cb_t cb){
    lv_obj_t *b = R_(p, x, y, w, 56, 28, g_pb_bg, LV_OPA_COVER); skin_box(b, "pbtn");   /* a theme's own pill, else the stock one */
    { const char *sn = !strcmp(ic, "play") ? "playsm" : ic; uint32_t ink = g_pb_ink ? g_pb_ink : K_INK; if(u2_sprite(sn, px)) IC_(b, sn, px, ix - x, iy - y, ink); else IC_(b, ic, px, ix - x, iy - y, ink); }
    hit(b, cb, NULL); press_fx(b);   /* the icon rides inside the button, so it pops with it */
}
/* the song rows of the dark album / artist pages: the theme's row colour at about 45% */
static uint32_t row_dark(void){ uint32_t c = K_ROWA; return (((c >> 16 & 255) * 5 / 11) << 16) | (((c >> 8 & 255) * 5 / 11) << 8) | ((c & 255) * 5 / 11); }
/* the ground of the album / artist pages: the extracted colour taken down to a really dark shade of itself (hue kept, never brighter than ~5.5%) */
static uint32_t page_black(void){
    uint32_t c = u2r()->bg; int r = c >> 16 & 255, g = c >> 8 & 255, b = c & 255, m = r > g ? (r > b ? r : b) : (g > b ? g : b);
    if(m > 14){ r = r * 14 / m; g = g * 14 / m; b = b * 14 / m; }
    int a = (r + g + b) / 3; r = (r + a) / 2; g = (g + a) / 2; b = (b + a) / 2;   /* half toward grey: the page, and the fade that ends in it, stay one near-black */
    return ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
}
/* the page's own cover, blown up to the screen's width at the top of the page (it scrolls away with the page), fading into pure black from gy down: clear at the top, solid by gy + gh * frac / 255 */
/* an artist without a picture: their own album covers tiled instead (1 = the cover itself, 2-4 = a grid of 2 x 2, the covers repeating to fill it); returns 0 when there is nothing to tile */
static int artist_collage(lv_obj_t *p, int ri, int kind, float x, float y, float w, float h, int rad){
    if(!D || ri < 0 || ri >= D->n_artists) return 0;
    const u2_artist *a = &D->artists[ri]; if(a->g && strstr(a->g, "/artist_wiki/")) return 0;   /* a real picture wins */
    const char *cv[4]; int n = 0;
    alb_prep(a); for(int j = 0; j < D->n_albums && n < 4; j++){ const u2_album *al = &D->albums[j]; if(alb_of(j) && al->g) cv[n++] = al->g; }
    if(n < 2) return 0;
    for(int k = 0; k < 4; k++){ int c = n == 2 ? ((k / 2) + (k % 2)) % 2 : n == 3 ? k % 3 : k; ART_K(kind, p, cv[c], x + (k % 2) * w / 2, y + (k / 2) * h / 2, w / 2, h / 2, k == 0 ? rad : 0); }
    return 1;
}
static int g_bd_art = -1;   /* set by the artist page just before its backdrop: the artist whose collage may stand in */
static void page_backdrop(lv_obj_t *sc, const char *g, int kind, float gy, float gh, int frac){
    if(!g) return; uint32_t pk_ = page_black();
    const lv_image_dsc_t *bn = g_bd_art >= 0 && D && g_bd_art < D->n_artists && D->artists[g_bd_art].banner ? u2_banner(D->artists[g_bd_art].banner, S(500), S(330)) : NULL;
    if(bn){   /* their own banner: across the top, a little darker, fading into the page by its lower edge */
        lv_obj_t *im = lv_image_create(sc); lv_image_set_src(im, bn); lv_obj_set_pos(im, 0, 0); lv_obj_remove_flag(im, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_t *dm = R_(sc, 0, 0, 500, 330, 0, 0x000000, 45); lv_obj_remove_flag(dm, LV_OBJ_FLAG_CLICKABLE);
        gy = 70; gh = 260; }
    else if(!(g_bd_art >= 0 && artist_collage(sc, g_bd_art, AK_ALBUM, 0, 0, 500, 500, 0))){ lv_obj_t *a = ART_K(kind, sc, g, 0, 0, 500, 500, 0); if(a) lv_obj_remove_flag(a, LV_OBJ_FLAG_CLICKABLE); }
    if(!bn){ lv_obj_t *dm = R_(sc, 0, 0, 500, 500, 0, 0x000000, 45); lv_obj_remove_flag(dm, LV_OBJ_FLAG_CLICKABLE); }   /* the whole cover a touch darker, before the fade */
    {   /* the fade is nb flat bands 8 css tall, each a little more opaque than the one above (an eased curve), cut on whole pixels so no seam shows the cover between them */
        const int nb = (int)(gh / 8);
        for(int i = 0; i < nb; i++){ float t = (i + 1.f) / nb; int o = (int)(255.f * t * t * (1.2f - .2f * t) + .5f); if(o > 255) o = 255;
            lv_obj_t *v = R_(sc, 0, gy + 8 * i, 500, 8, 0, pk_, o); lv_obj_remove_flag(v, LV_OBJ_FLAG_CLICKABLE); }
        R_(sc, 0, gy + 8 * nb, 500, 80, 0, pk_, LV_OPA_COVER);   /* the ground below the fade, so nothing of the cover shows past it */
    }
}
void u2_album_create(lv_obj_t *root, int ai){
    g_pb_bg = K_CHIP;
    if(!D || ai < 0 || ai >= D->n_albums) return;
    g_tg = D->albums[ai].g && strchr(D->albums[ai].g, 1) ? D->albums[ai].g : NULL;
    const u2_album *a = &D->albums[ai];
    g_alb = ai; g_alroot = root; g_alveil = NULL;
    root_bg(root, page_black());
    lv_obj_t *sc = scroller(root, 0, 500, LV_DIR_VER);
    page_backdrop(sc, a->g, AK_ALBUM, 40, 416, 255);
    ART_K(AK_ALBUM, sc, a->g, 150, 82, 200, 200, 0);
    { lv_obj_t *big = R_(sc, 30, 284, 440, 118, 0, 0, LV_OPA_TRANSP); hit(big, alb_artist, NULL); }   /* everything between the cover and the buttons opens the artist */
    T_fit(sc, a->name, 31, 19, 700, K_LIGHT, LV_OPA_COVER, 50, 290, 400, 38, LV_TEXT_ALIGN_CENTER);
    {   /* "Artist >": the pair is centred, the chevron follows the real text width */
        const lv_font_t *af = FN(16, 600); float tw = lv_text_get_width(a->artist, strlen(a->artist), af, 0) / 0.72f;
        if(tw > 150) tw = 150;
        float left = 250 - (tw + 5 + 12) / 2;
        lv_obj_t *ah = R_(sc, left - 10, 336, tw + 40, 32, 0, 0, LV_OPA_TRANSP); hit(ah, alb_artist, NULL);   /* the artist name opens the artist; name and chevron pop together */
        T_(ah, a->artist, 16, 600, K_MUTE, LV_OPA_COVER, 10, 6, tw + 3, 20, LV_TEXT_ALIGN_LEFT);
        { lv_obj_t *ch = IC_(ah, "chev", 12, 10 + tw + 5, 8, K_MUTE); if(ch) hint_arm(H_CHA, ch, HK_SCALE, 150); }
    }
    char m[96]; { int o = 0, mins = (a->dur_s + 30) / 60;   /* "2014 . Indie . 8 songs . 34 min": the year and the genre are left out when unknown, the total when the library has no lengths */
        if(a->year > 0) o += snprintf(m + o, sizeof m - o, "%d \xC2\xB7 ", a->year);
        if(a->genre && a->genre[0]) o += snprintf(m + o, sizeof m - o, "%s \xC2\xB7 ", a->genre);
        { char t[32]; o += snprintf(m + o, sizeof m - o, "%s", u2cnt(t, sizeof t, a->n_songs, "%d song", "%d songs")); }
        if(a->dur_s > 0){
            if(mins >= 60){ o += snprintf(m + o, sizeof m - o, " \xC2\xB7 %d hr", mins / 60); if(mins % 60) snprintf(m + o, sizeof m - o, " %d min", mins % 60); }
            else snprintf(m + o, sizeof m - o, " \xC2\xB7 %d min", mins < 1 ? 1 : mins); } }
    float mw = lv_text_get_width(m, strlen(m), FN(14, 600), 0) / 0.72f + 28; if(mw > 330) mw = 330; if(mw < 70) mw = 70;   /* the chip is as wide as its text (never narrower than before) */
    R_(sc, 250 - mw / 2, 374, mw, 24, 12, K_META, LV_OPA_COVER);
    T_(sc, m, 14, 600, K_MUTE, LV_OPA_COVER, 250 - mw / 2, 374, mw, 24, LV_TEXT_ALIGN_CENTER);
    pbtn(sc, 100, 410, 100, "shuffle", 22, 135, 423, alb_shuf);
    pbtn(sc, 212, 410, 120, "play", 23, 256, 422, alb_play);
    lv_obj_t *mo = R_(sc, 344, 410, 56, 56, -1, K_META, LV_OPA_COVER);   /* the three dots' round button */
    { lv_obj_t *db = skin_sprite(mo, "dotsbtn", U2W_DOTSBTN, 0, 0); if(db){ lv_obj_set_style_bg_opa(mo, LV_OPA_TRANSP, 0); lv_obj_remove_flag(db, LV_OBJ_FLAG_CLICKABLE); } }   /* a theme's round button behind the symbol */
    IC_(mo, "dots", 19, 15, 15, K_CHIP); hit(mo, alb_menu, NULL);
    int k = 0;
    for(int i = 0; i < D->n_songs; i++){
        const u2_song *sg = &D->songs[i]; if(sg->ai != ai) continue;
        float y = 496 + k * 74;   /* the artist page's Top songs rows: dark, 56 px art, big title, a quiet line under it */
        lv_obj_t *h = R_(sc, 64, y, 372, 70, 3, row_dark(), LV_OPA_COVER);   /* as wide as the Home song list */
        ART_K(AK_SONG, h, sg->g, 10, 7, 56, 56, 3);
        T_(h, sg->title, 25, D->now == i ? 700 : 600, K_LIGHT, LV_OPA_COVER, 78, 8, 284, 29, LV_TEXT_ALIGN_LEFT);
        char d[12]; snprintf(d, sizeof d, "%d:%02d", sg->dur_s / 60, sg->dur_s % 60);
        T_(h, d, 18, 500, K_MUTE, LV_OPA_COVER, 78, 38, 284, 22, LV_TEXT_ALIGN_LEFT);
        hit(h, song_tap, (void *)(intptr_t)i); swipe_attach(h, SW_SONG, i);
        k++;
    }
    R_(sc, 0, 496 + k * 74 + 80, 4, 4, 0, 0, LV_OPA_TRANSP);
    u2_island(root, 1);
    u2_mini(root);
}
static int g_art_i = -1;
static void art_play(lv_event_t *e){ (void)e; if(A && A->play_album && g_art_i >= 0) A->play_album(-(g_art_i + 1), 0); }
static void art_shuf(lv_event_t *e){ (void)e; if(A && A->play_album && g_art_i >= 0){ A->play_album(-(g_art_i + 1), 1); u2_toast(tr("Shuffling")); } }
/* a sideways fade at the edge of the Top songs strip: the next page is there. right = 1 fades the strip's right edge */
static lv_obj_t *fade_h(lv_obj_t *p, uint32_t bg, int right, float x, float y, float w, float h){
    lv_obj_t *o = lv_obj_create(p); lv_obj_remove_style_all(o); lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_grad_dsc_t *g = &g_hfg[right]; g->dir = LV_GRAD_DIR_HOR; g->stops_count = 2;
    g->stops[0] = (lv_gradient_stop_t){ .color = C(bg), .opa = right ? 0 : 255, .frac = 0 };
    g->stops[1] = (lv_gradient_stop_t){ .color = C(bg), .opa = right ? 255 : 0, .frac = 255 };
    lv_obj_set_style_bg_color(o, C(bg), 0); lv_obj_set_style_bg_grad(o, g, 0); lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_pos(o, S(x), S(y)); lv_obj_set_size(o, S(x + w) - S(x), S(y + h) - S(y));
    u2_bind(o, 7, 0, 0);   /* the fade is the ground's colour, and the ground eases to the page's art: it must ease with it, not stay the playing song's */
    return o;
}
#define AP_DY 14   /* the artist page: how far the name, the buttons and everything under them sit below the portrait */
#define AP_PAGE 296
#define AP_RH 74   /* a top-songs row: its height plus the gap below it */
static lv_obj_t *g_apstrip, *g_apdot[16], *g_aprg, *g_aplg; static int g_apn, g_appg = -1;
static void apfade_exec(void *o, int32_t v){ lv_obj_set_style_opa((lv_obj_t *)o, (lv_opa_t)v, 0); }
static void apfade_to(lv_obj_t *o, int target){   /* the edge fade eases in and out rather than popping */
    if(!o) return; int cur = lv_obj_get_style_opa(o, 0); lv_anim_delete(o, apfade_exec); if(cur == target) return;
    lv_anim_t a; lv_anim_init(&a); lv_anim_set_var(&a, o); lv_anim_set_exec_cb(&a, apfade_exec); lv_anim_set_values(&a, cur, target); lv_anim_set_duration(&a, 220); lv_anim_start(&a);
}
static int g_ap0, g_apx;
static void ap_page_ev(lv_event_t *e){   /* like the speed dial: no coasting, a release past a short drag lands on the next / previous page */
    lv_obj_t *o = lv_event_get_target_obj(e); lv_event_code_t c = lv_event_get_code(e); int pw = S(AP_PAGE); if(g_dpin) return;
    if(c == LV_EVENT_SCROLL_BEGIN){ lv_anim_delete(o, dial_pg_exec); g_ap0 = (int)lroundf(lv_obj_get_scroll_x(o) / (float)pw); g_apx = (int)lv_obj_get_scroll_x(o); }
    else if(c == LV_EVENT_SCROLL_END && !lv_anim_get(o, dial_pg_exec)){
        int sx = (int)lv_obj_get_scroll_x(o), moved = sx - g_apx, pg = g_ap0;
        if(moved > pw / 7) pg = g_ap0 + 1; else if(moved < -pw / 7) pg = g_ap0 - 1;
        if(pg < 0) pg = 0; if(pg > g_apn - 1) pg = g_apn - 1;
        lv_anim_t a; lv_anim_init(&a); lv_anim_set_var(&a, o); lv_anim_set_exec_cb(&a, dial_pg_exec); lv_anim_set_values(&a, sx, pg * pw);
        lv_anim_set_duration(&a, 260); lv_anim_set_path_cb(&a, lv_anim_path_ease_out); lv_anim_start(&a);
    }
}
static void ap_pg(lv_event_t *e){   /* the page dots and the edge fades follow the strip */
    (void)e; if(!g_apstrip || !lv_obj_is_valid(g_apstrip) || g_apn < 2) return;
    int pg = (int)lrintf(lv_obj_get_scroll_x(g_apstrip) / (AP_PAGE * 0.72f)); if(pg < 0) pg = 0; if(pg >= g_apn) pg = g_apn - 1;
    if(pg == g_appg) return; int first = g_appg < 0; g_appg = pg;
    for(int i = 0; i < g_apn; i++) if(g_apdot[i]){ lv_obj_set_style_bg_color(g_apdot[i], C(i == pg ? K_LIGHT : u2r()->line), 0); if(i == pg && !first) pulse(g_apdot[i], 150); }
    apfade_to(g_aprg, pg >= g_apn - 1 ? 0 : 255);
}
#define AG_COLS 3      /* artist page: albums per row in the cover grid */
#define AG_SIDE 22     /* css px kept free left and right of the grid */
#define AG_GAP  4      /* css px between covers */
#define AP_HX   70     /* the "Top songs" / "Albums" headers' left edge (css) */
static void ap_open_songs(lv_event_t *e){ (void)e; u2_hint_mark(H_CHT); if(g_art_i >= 0) u2dev_open_alist(g_art_i, 0); }
static void ap_open_albums(lv_event_t *e){ (void)e; u2_hint_mark(H_CHB); if(g_art_i >= 0) u2dev_open_alist(g_art_i, 1); }
static void ap_open_singles(lv_event_t *e){ (void)e; if(g_art_i >= 0) u2dev_open_alist(g_art_i, 2); }
/* a section header: white title on the left, a chevron on the right; the whole row opens the full list */
static void ap_header(lv_obj_t *sc, const char *title, float y, lv_event_cb_t cb){
    lv_obj_t *r = R_(sc, AP_HX - 10, y - 6, 500 - 2 * (AP_HX - 10), 32, 0, 0, LV_OPA_TRANSP); hit(r, cb, NULL);
    T_(r, title, 26, 700, 0xffffff, LV_OPA_COVER, 10, 2, 280, 30, LV_TEXT_ALIGN_LEFT);
    {   /* the chevron: a black round button with a hand-drawn arrow, centred in it (a line, sharp at any size, not the scaled 12 px icon) */
        enum { CH_D = 52 };   /* css px: the circle's diameter; the arrow's points below are centred for S(52) = 37 panel px */
        static const lv_point_precise_t PT[3] = { { 15, 12 }, { 22, 19 }, { 15, 26 } };
        lv_obj_add_flag(r, LV_OBJ_FLAG_OVERFLOW_VISIBLE);   /* the circle is taller than the header row */
        float rw = 500 - 2 * (AP_HX - 10);
        lv_obj_t *c = R_(r, rw - 38 + 15 - CH_D / 2.0f, 1 + 15 - CH_D / 2.0f, CH_D, CH_D, -1, 0x000000, LV_OPA_COVER); lv_obj_remove_flag(c, LV_OBJ_FLAG_CLICKABLE); if(cb != ap_open_singles) hint_arm(cb == ap_open_songs ? H_CHT : H_CHB, c, HK_SCALE, 70);
        lv_obj_t *l = lv_line_create(c); lv_obj_remove_style_all(l); lv_line_set_points(l, PT, 3); lv_obj_set_pos(l, 0, 0); lv_obj_set_size(l, S(CH_D), S(CH_D));
        lv_obj_set_style_line_width(l, 4, 0); lv_obj_set_style_line_rounded(l, true, 0); lv_obj_set_style_line_color(l, C(0xffffff), 0); lv_obj_remove_flag(l, LV_OBJ_FLAG_CLICKABLE);
    }
}
void u2_artist_create(lv_obj_t *root, int ri){
    if(!D || ri < 0 || ri >= D->n_artists) return;
    const u2_artist *a = &D->artists[ri];
    g_tg = artist_theme_g(ri);
    root_bg(root, page_black());
    lv_obj_t *sc = scroller(root, 0, 500, LV_DIR_VER);
    g_bd_art = ri; page_backdrop(sc, a->g, AK_ARTIST, 20, 400, 255); g_bd_art = -1;
    { lv_obj_t *pc = R_(sc, 130, 66, 240, 240, -1, 0, LV_OPA_TRANSP); lv_obj_add_flag(pc, LV_OBJ_FLAG_OVERFLOW_VISIBLE); lv_obj_set_style_clip_corner(pc, true, 0); lv_obj_remove_flag(pc, LV_OBJ_FLAG_CLICKABLE);
      if(!artist_collage(pc, ri, AK_ALBUM, 0, 0, 240, 240, 0)) ART_K(AK_ARTIST, sc, a->g, 130, 66, 240, 240, -1); }
    T_fit(sc, a->name, 56, 32, 700, K_LIGHT, LV_OPA_COVER, 50, 316 + AP_DY, 400, 62, LV_TEXT_ALIGN_CENTER);
    char m[80], c1[32], c2[32]; snprintf(m, sizeof m, "%s \xC2\xB7 %s", u2cnt(c1, sizeof c1, a->n_songs, "%d song", "%d songs"), u2cnt(c2, sizeof c2, a->n_albums, "%d album", "%d albums"));
    T_(sc, m, 19, 600, K_MUTE, LV_OPA_COVER, 0, 404 + AP_DY, 500, 23, LV_TEXT_ALIGN_CENTER);
    g_art_i = ri; g_arroot = root;
    g_pb_bg = u2r()->a1; g_pb_ink = cr_(g_pb_bg, 0x101010) >= cr_(g_pb_bg, 0xffffff) ? 0x101010 : 0xffffff;   /* the accent, with whichever ink reads on it */
    pbtn(sc, 110, 446 + AP_DY, 120, "shuffle", 22, 155, 459 + AP_DY, art_shuf);
    pbtn(sc, 270, 446 + AP_DY, 120, "play", 23, 318, 458 + AP_DY, art_play);
    g_pb_bg = K_CHIP; g_pb_ink = 0;
    ap_header(sc, tr("Top songs"), 524 + AP_DY, ap_open_songs);
    int k = 0;
    lv_obj_t *strip = lv_obj_create(sc); lv_obj_remove_style_all(strip);   /* top songs: three pages of three, a sideways drag pages through them */
    lv_obj_set_pos(strip, S(108), S((556 + AP_DY))); lv_obj_set_size(strip, S(AP_PAGE + 28), S(AP_RH * 3));   /* 28 css wider than a page: the first edge of the next page shows */
    lv_obj_set_scroll_dir(strip, LV_DIR_HOR); lv_obj_set_scrollbar_mode(strip, LV_SCROLLBAR_MODE_OFF);
    lv_obj_add_flag(strip, LV_OBJ_FLAG_CLICKABLE); lv_obj_clear_flag(strip, LV_OBJ_FLAG_SCROLL_MOMENTUM); lv_obj_clear_flag(strip, LV_OBJ_FLAG_SCROLL_CHAIN_HOR);
    lv_obj_add_event_cb(strip, ap_page_ev, LV_EVENT_ALL, NULL);
    static int top[48]; int nt = 0;   /* every song of the artist, A to Z (the strip pages through them three at a time) */
    for(int i = 0; i < D->n_songs && nt < 48; i++){ const u2_song *sg = &D->songs[i]; if(!sg->artist || !cr_has(sg->artist, a->name)) continue; top[nt++] = i; }
    qsort(top, nt, sizeof top[0], song_cmp);
    for(k = 0; k < nt; k++){
        int i = top[k]; const u2_song *sg = &D->songs[i];
        float x = 7 + (k / 3) * AP_PAGE, y = (k % 3) * AP_RH;
        uint32_t dk_ = row_dark();
        lv_obj_t *row = R_(strip, x, y, AP_PAGE - 14, AP_RH - 4, 3, dk_, LV_OPA_COVER); lv_obj_add_flag(row, LV_OBJ_FLAG_SNAPPABLE); if(k % 3) lv_obj_remove_flag(row, LV_OBJ_FLAG_SNAPPABLE);
        ART_K(AK_SONG, row, sg->g, 10, 7, 56, 56, 3);
        T_(row, sg->title, 25, 600, K_LIGHT, LV_OPA_COVER, 78, 8, AP_PAGE - 14 - 88, 29, LV_TEXT_ALIGN_LEFT);
        char pl[96]; if(sg->plays > 0) u2cnt(pl, sizeof pl, sg->plays, "%d play", "%d plays"); else snprintf(pl, sizeof pl, "%s", sg->album ? sg->album : "");
        T_(row, pl, 18, 500, K_MUTE, LV_OPA_COVER, 78, 38, AP_PAGE - 14 - 88, 22, LV_TEXT_ALIGN_LEFT);
        hit(row, song_tap, (void *)(intptr_t)i); hold(row, song_hold, (void *)(intptr_t)i);
    }
    int np = (k + 2) / 3;
    for(int pgi = 0; pgi < np; pgi++){ lv_obj_t *an = R_(strip, pgi * AP_PAGE, 0, AP_PAGE + 28, 4, 0, 0, LV_OPA_TRANSP); lv_obj_add_flag(an, LV_OBJ_FLAG_SNAPPABLE); lv_obj_remove_flag(an, LV_OBJ_FLAG_CLICKABLE); }
    g_apstrip = strip; g_apn = np < 16 ? np : 16; g_appg = -1; g_aprg = g_aplg = NULL; for(int i = 0; i < 16; i++) g_apdot[i] = NULL;
    float ay = (556 + AP_DY) + 3 * AP_RH + 26;
    if(np > 1){   /* the hint that these swipe: the edge of the next page fades in at the right, the same page dots as the speed dial under the strip */
        g_nobind = 1; g_aprg = fade_h(sc, page_black(), 1, 108 + AP_PAGE + 28 - 40, (556 + AP_DY), 42, AP_RH * 3); g_nobind = 0;   /* a few px past the strip's edges: no unfaded sliver at either side */
        float w = g_apn * 9 + (g_apn - 1) * 6, x0 = 250 - w / 2; g_nobind = 1;
        for(int i = 0; i < g_apn; i++) g_apdot[i] = R_(sc, x0 + i * 15, (556 + AP_DY) + 3 * AP_RH + 6, 9, 9, -1, i == 0 ? K_LIGHT : u2r()->line, LV_OPA_COVER);
        g_nobind = 0; ay += 18;
        lv_obj_add_event_cb(strip, ap_pg, LV_EVENT_SCROLL, NULL); ap_pg(NULL);
    }
    int na = 0;
    alb_prep(a); for(int j = 0; j < D->n_albums; j++){ if(!alb_of(j)) continue; na++; }
    int nal = 0; for(int j = 0; j < D->n_albums; j++) if(alb_of(j) && D->albums[j].n_songs != 1) nal++;
    if(nal) ap_header(sc, tr("Albums"), ay, ap_open_albums);
    int ak = 0;   /* the artist's albums, then their singles (one-song releases): grids of just the cover art, AG_COLS across, with a small gap and a margin at each side */
    float tw = (500.0f - 2 * AG_SIDE - (AG_COLS - 1) * AG_GAP) / AG_COLS; float gy0 = ay, gend = ay;
    for(int pass = 0; pass < 2; pass++){
        int cnt = 0; for(int j = 0; j < D->n_albums; j++) if(alb_of(j) && ((D->albums[j].n_songs == 1) == (pass == 1))) cnt++;
        if(!cnt){ continue; }
        if(pass == 1 && !nal) gend = ay - 6;
        if(pass == 1){ gy0 = gend + 6; ap_header(sc, tr("Singles"), gy0, ap_open_singles); }
        ak = 0;
        for(int j = 0; j < D->n_albums; j++){
            const u2_album *al = &D->albums[j]; if(!alb_of(j) || ((al->n_songs == 1) != (pass == 1))) continue;
            float gx0 = AG_SIDE;
            lv_obj_t *tile = R_(sc, gx0 + (ak % AG_COLS) * (tw + AG_GAP), gy0 + 30 + (ak / AG_COLS) * (tw + AG_GAP), tw, tw, 0, 0, LV_OPA_TRANSP);
            ART_K(AK_ALBUM, tile, al->g, 0, 0, tw, tw, 0);
            { static lv_grad_dsc_t sg; sg.dir = LV_GRAD_DIR_VER; sg.stops_count = 2;
              sg.stops[0] = (lv_gradient_stop_t){ .color = C(0x000000), .opa = 0, .frac = 0 }; sg.stops[1] = (lv_gradient_stop_t){ .color = C(0x000000), .opa = 150, .frac = 255 };
              lv_obj_t *sc2 = R_(tile, 0, tw * 0.45f, tw, tw * 0.55f, 0, 0x000000, LV_OPA_COVER); lv_obj_set_style_bg_grad(sc2, &sg, 0); lv_obj_remove_flag(sc2, LV_OBJ_FLAG_CLICKABLE); }
            { lv_obj_t *tl = T_(tile, al->name, 22, 700, 0xffffff, LV_OPA_COVER, 8, tw - 34, tw - 14, 28, LV_TEXT_ALIGN_LEFT); lv_label_set_long_mode(tl, LV_LABEL_LONG_DOT); lv_obj_remove_flag(tl, LV_OBJ_FLAG_CLICKABLE); }
            hit(tile, album_tap, (void *)(intptr_t)j); hold(tile, album_hold, (void *)(intptr_t)j);
            ak++;
        }
        for(int e = ak; ak > 0 && e % AG_COLS; e++){
            lv_obj_t *ph = R_(sc, AG_SIDE + (e % AG_COLS) * (tw + AG_GAP), gy0 + 30 + (e / AG_COLS) * (tw + AG_GAP), tw, tw, 0, row_dark() - (row_dark() / 8 & 0x1f1f1f), LV_OPA_COVER); lv_obj_remove_flag(ph, LV_OBJ_FLAG_CLICKABLE);
        }
        gend = gy0 + 30 + ((ak + AG_COLS - 1) / AG_COLS) * (tw + AG_GAP);
    }
    {   /* the photo's credit (author, licence, source), kept beside the picture by the fetch */
        const char *sp = a->g ? strchr(a->g, 1) : NULL; char cf[160], cr[200] = "";
        if(sp && strstr(sp, "/artist_wiki/") && strlen(sp + 1) > 4 && strlen(sp + 1) < 150){ snprintf(cf, sizeof cf, "%.*s.txt", (int)strlen(sp + 1) - 4, sp + 1); FILE *cfp = fopen(cf, "r"); if(cfp){ if(fgets(cr, sizeof cr, cfp)){ cr[strcspn(cr, "\r\n")] = 0; } fclose(cfp); } }
        if(cr[0]){ lv_obj_t *cl = T_(sc, cr, 13, 500, K_MUTE, LV_OPA_COVER, 40, gend + 20, 420, 40, LV_TEXT_ALIGN_CENTER); lv_label_set_long_mode(cl, LV_LABEL_LONG_WRAP); lv_obj_remove_flag(cl, LV_OBJ_FLAG_CLICKABLE); }
    }
    R_(sc, 0, gend + 180, 4, 4, 0, 0, LV_OPA_TRANSP);

    u2_mini(root);
}

/* the full list behind a header's chevron: kind 0 = every song by the artist, best first; kind 1 = their albums (the rows the page used to show) */
void u2_alist_create(lv_obj_t *root, int ri, int kind){
    if(!D || ri < 0 || ri >= D->n_artists) return;
    const u2_artist *a = &D->artists[ri];
    g_tg = artist_theme_g(ri); g_art_i = ri;
    root_bg(root, u2r()->bg); ground_fx_s(root, "genres");
    lv_obj_t *sc = scroller(root, 116, 384, LV_DIR_VER);
    int n = 0;
    if(kind == 0){
        static int idx[400];
        for(int i = 0; i < D->n_songs && n < 400; i++){
            const u2_song *sg = &D->songs[i]; if(!sg->artist || !cr_has(sg->artist, a->name)) continue;
            idx[n++] = i;
        }
        qsort(idx, n, sizeof idx[0], song_cmp);
        for(int k = 0; k < n; k++){
            const u2_song *sg = &D->songs[idx[k]]; float y = k * SL_H;
            lv_obj_t *row = R_(sc, 64, y, 372, 64, 3, D->now == idx[k] ? u2r()->surf : 0, D->now == idx[k] ? LV_OPA_COVER : LV_OPA_TRANSP);
            ART_K(AK_SONG, row, sg->g, 12, 5, 54, 54, 8);
            if(D->now != idx[k]) R_(row, 80, 63, 292, 1, 0, 0xffffff, 20);
            T_(row, sg->title, 25, 700, 0xffffff, LV_OPA_COVER, 80, 6.5f, 280, 29, LV_TEXT_ALIGN_LEFT);
            char sub[96]; if(sg->plays > 0) u2cnt(sub, sizeof sub, sg->plays, "%d play", "%d plays"); else snprintf(sub, sizeof sub, "%s", sg->album ? sg->album : "");
            T_(row, sub, 19, 500, K_MUTE, LV_OPA_COVER, 80, 35.5f, 280, 22, LV_TEXT_ALIGN_LEFT);
            hit(row, song_tap, (void *)(intptr_t)idx[k]); swipe_attach(row, SW_SONG, idx[k]);
        }
    } else {
        alb_prep(a);
        for(int j = 0; j < D->n_albums; j++){
            const u2_album *al = &D->albums[j]; if(!alb_of(j) || ((al->n_songs == 1) != (kind == 2))) continue;
            lv_obj_t *row = R_(sc, 64, n * SL_H, 372, 64, 3, 0, LV_OPA_TRANSP);
            ART_K(AK_ALBUM, row, al->g, 12, 5, 54, 54, 8);
            R_(row, 80, 63, 292, 1, 0, 0xffffff, 20);
            T_(row, al->name, 25, 700, 0xffffff, LV_OPA_COVER, 80, 6.5f, 280, 29, LV_TEXT_ALIGN_LEFT);
            char sn[32]; u2cnt(sn, sizeof sn, al->n_songs, "%d song", "%d songs");
            T_(row, sn, 19, 500, K_MUTE, LV_OPA_COVER, 80, 35.5f, 280, 22, LV_TEXT_ALIGN_LEFT);
            hit(row, album_tap, (void *)(intptr_t)j); hold(row, album_hold, (void *)(intptr_t)j); swipe_attach(row, SW_ALBUM, j);
            n++;
        }
    }
    if(n < 1) T_(sc, tr(kind == 0 ? "No songs" : kind == 2 ? "No singles" : "No albums"), 26, 600, K_MUTE, LV_OPA_COVER, 50, 120, 400, 40, LV_TEXT_ALIGN_CENTER);
    R_(sc, 0, n * SL_H + 110, 4, 4, 0, 0, LV_OPA_TRANSP);
    T_(root, tr(kind == 0 ? "Top songs" : kind == 2 ? "Singles" : "Albums"), 28, 700, K_LIGHT, LV_OPA_COVER, 70, 74, 360, 34, LV_TEXT_ALIGN_CENTER);
    u2_island(root, 1);
    u2_mini(root);
}

/* test hooks (the simulator's invariant checks): what the chrome currently shows */
int u2_dbg_island_art(void){ for(int i = 0; i < 8; i++) if(g_isls[i].p) return 1; return 0; }
static int mini_up(void){ if(!D || D->now < 0) return 0; for(int i = 0; i < 8; i++) if(g_minis[i].p && lv_obj_is_valid(g_minis[i].p) && lv_obj_get_style_translate_y(g_minis[i].p, 0) == 0) return 1; return 0; }
int u2_dbg_mini(void){ for(int i = 0; i < 8; i++) if(g_minis[i].p) return 1; return 0; }
int u2_dbg_np_song(void){ return g_nsong; }
int u2_dbg_np_ser(void){ return g_nser; }
/* test hook: does the queue view show exactly what the player's lists say? (1 = yes, or no live queue) */
int u2_dbg_queue_ok(void){
    if(!Q.root || Q.drag >= 0 || g_sw.on || !D) return 1;
    int si[QMAX], pi; uint32_t key[QMAX]; int n = qv_seq(si, key, &pi);
    if(n != Q.n) return 0; for(int i = 0; i < n; i++){ if(Q.e[i].key != key[i]) return 0; if(Q.e[i].play != (i == pi)) return 0; }
    return 1;
}

void u2_toast_err_pub(int code, const char *msg){ u2_toast_err(code, msg); }
void u2_toast_pub(const char *msg){ u2_toast(msg); }   /* main.c: the player's "Starting..." looks like every other confirmation */

/* the playing song changed: every colour the pages took from its cover is rebuilt in place (rows keep nothing but their scroll to the top) */
uint32_t u2_theme_fp(void){ const u2_roles *r = u2r(); return (r->bg * 31u) ^ (r->a1 * 131u) ^ (r->a2 * 7u) ^ (r->line * 17u) ^ (r->row * 3u); }   /* what the colours are right now */
int u2_artist_open_idx(void){ return g_arroot && lv_obj_is_valid(g_arroot) ? g_art_i : -1; }   /* the artist page being shown, or -1 */
void u2_retheme(int which){   /* 0 album page, 1 artist page, 2 genre page, 3 queue overlay */
    if(which == 0 && g_alroot && lv_obj_is_valid(g_alroot) && g_alb >= 0){ int a = g_alb; lv_obj_clean(g_alroot); u2_album_create(g_alroot, a); }
    else if(which == 1 && g_arroot && lv_obj_is_valid(g_arroot) && g_art_i >= 0){ int a = g_art_i; lv_obj_clean(g_arroot); u2_artist_create(g_arroot, a); }
    else if(which == 2 && g_gnroot && lv_obj_is_valid(g_gnroot) && g_gnr >= 0){ int a = g_gnr; lv_obj_clean(g_gnroot); u2_genre_create(g_gnroot, a); }
    else if(which == 3 && g_qopen && g_qpanel && Q.root && !UD.on && Q.drag < 0){ lv_obj_t *r = g_qpanel; lv_obj_clean(r); qv_build(r); }
}

/* which page's art themes the screen now: 0 none (the playing song), 1 the album page, 2 the artist page; returns 1 when the theme source changed */
int u2_theme_page(int kind){
    const char *n = NULL;
    if(kind == 1 && D && g_alb >= 0 && g_alb < D->n_albums) n = D->albums[g_alb].g;
    else if(kind == 2) n = artist_theme_g(g_art_i);
    else if(kind == 3 && g_tab == 0 && D && D->n_albums > 0){ int c = (int)lrintf(g_fd.v); if(c < 0) c = 0; if(c > D->n_albums) c = D->n_albums; n = c == 0 ? rnd_cur() : D->albums[c - 1].g; }
    if(n == g_tg) return 0; g_tg = n; return 1;
}

/* ---- lock screen, style "Now Playing": lopsided on purpose. The time sits top left, the cover is a huge circle bleeding off the bottom left with its own progress arc,
 * the song name sits on the cover, and three chevrons on the right say "swipe down". Colours come from the playing song's theme like every other screen. ---- */
static const lv_point_precise_t LK_CH[3] = { { 0, 0 }, { 9, 7 }, { 18, 0 } };
static lv_obj_t *g_lk_arc; static int g_lk_song = -2, g_lk_play = -1;
static void lk_arc_gone(lv_event_t *e){ (void)e; g_lk_arc = NULL; }
static void lk_pct(void){
    if(!g_lk_arc || !D) return;
    const u2_song *sg = D->now >= 0 && D->now < D->n_songs ? &D->songs[D->now] : NULL;
    int pct = sg && sg->dur_s ? (D->pos_s * 100) / sg->dur_s : 0; lv_arc_set_value(g_lk_arc, pct < 0 ? 0 : pct > 100 ? 100 : pct);
}
int u2_lock_stale(void){ return D && (D->now != g_lk_song || (int)D->playing != g_lk_play); }
void u2_lock_tick(void){ lk_pct(); }
lv_obj_t *u2_lock_create(lv_obj_t *root){
    if(!root) return NULL; g_tg = NULL;
    g_lk_song = D ? D->now : -2; g_lk_play = D ? (int)D->playing : -1;
    root_bg(root, 0x050507); { (void)u2r(); const u2_img_t *lb = bd_get("lock"); if(lb && lb != &g_ta.bg){ lv_obj_t *im = lv_image_create(root); lv_image_set_src(im, &lb->d); lv_image_set_pivot(im, 0, 0); lv_image_set_scale_x(im, 256 * 360 / lb->d.header.w); lv_image_set_scale_y(im, 256 * 360 / lb->d.header.h); lv_obj_set_pos(im, 0, 0); lv_obj_remove_flag(im, LV_OBJ_FLAG_CLICKABLE); } }
    const u2_song *sg = D && D->now >= 0 && D->now < D->n_songs ? &D->songs[D->now] : NULL;
    const float cx = 56, cy = 660, cr = 330;   /* the cover: its top edge crosses the screen at the left and sweeps down to the right */
    ART_K(AK_SONG, root, sg ? sg->g : NULL, cx - cr, cy - cr, cr * 2, cr * 2, -1);
    lv_obj_t *arc = lv_arc_create(root); lv_obj_remove_style_all(arc);   /* the progress arc rides the cover's edge: only the part on screen is its range */
    float ar = cr + 14; lv_obj_set_size(arc, S(ar * 2), S(ar * 2)); lv_obj_set_pos(arc, S(cx) - S(ar), S(cy) - S(ar));
    lv_arc_set_rotation(arc, 0); lv_arc_set_bg_angles(arc, 262, 330); lv_arc_set_range(arc, 0, 100);
    int pct = sg && sg->dur_s ? (D->pos_s * 100) / sg->dur_s : 0; lv_arc_set_value(arc, pct < 0 ? 0 : pct > 100 ? 100 : pct);
    lv_obj_set_style_arc_width(arc, S(4), LV_PART_MAIN); lv_obj_set_style_arc_color(arc, C(u2r()->line), LV_PART_MAIN); lv_obj_set_style_arc_rounded(arc, true, LV_PART_MAIN);
    lv_obj_set_style_arc_width(arc, S(4), LV_PART_INDICATOR); lv_obj_set_style_arc_color(arc, C(K_LIGHT), LV_PART_INDICATOR); lv_obj_set_style_arc_rounded(arc, true, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(arc, C(K_LIGHT), LV_PART_KNOB); lv_obj_set_style_bg_opa(arc, LV_OPA_COVER, LV_PART_KNOB); lv_obj_set_style_pad_all(arc, S(2), LV_PART_KNOB);
    lv_obj_remove_flag(arc, LV_OBJ_FLAG_CLICKABLE);
    g_lk_arc = arc; lv_obj_add_event_cb(arc, lk_arc_gone, LV_EVENT_DELETE, NULL);
    char t[16]; if(D) clock_str(t, sizeof t); else t[0] = 0;
    clk_reg(T_(root, t, 72, 550, K_LIGHT, LV_OPA_COVER, 70, 78, 340, 84, LV_TEXT_ALIGN_LEFT));
    T_(root, D && D->playing ? tr("Currently Playing") : tr("Paused"), 20, 500, K_MUTE, LV_OPA_COVER, 74, 178, 300, 24, LV_TEXT_ALIGN_LEFT);
    if(sg) T_fit(root, sg->title, 26, 18, 700, K_LIGHT, LV_OPA_COVER, 92, 408, 270, 32, LV_TEXT_ALIGN_LEFT);
    for(int i = 0; i < 3; i++){   /* swipe down: three chevrons that fade down the right edge */
        { const lv_image_dsc_t *cs = u2_sprite("lockchev", U2W_LOCKCHEV); if(cs){ lv_obj_t *ci = lv_image_create(root); lv_image_set_src(ci, cs); skin_place(ci, "lockchev", U2W_LOCKCHEV, S(442), S(214 + i * 22), 1, 1, NULL); lv_obj_set_style_image_opa(ci, (lv_opa_t)(230 - i * 80), 0); lv_obj_remove_flag(ci, LV_OBJ_FLAG_CLICKABLE); continue; } }
        lv_obj_t *l = lv_line_create(root); lv_line_set_points(l, LK_CH, 3);
        lv_obj_set_style_line_width(l, S(3), 0); lv_obj_set_style_line_color(l, C(K_LIGHT), 0); lv_obj_set_style_line_rounded(l, true, 0);
        lv_obj_set_style_line_opa(l, (lv_opa_t)(230 - i * 80), 0); lv_obj_set_pos(l, S(442), S(214 + i * 22)); lv_obj_set_size(l, S(20), S(10));
        lv_obj_remove_flag(l, LV_OBJ_FLAG_CLICKABLE);
    }
    return root;
}
