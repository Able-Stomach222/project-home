/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "ui2_themes.h"
#include "ui2_font.h"   /* the glyph sheet sizes: one definition, shared with the player and the tools */
#include <ctype.h>
#include <math.h>
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <stdarg.h>
#ifndef U2T_HOST
#include "sdio.h"
#define SD_BEGIN() sd_io_begin()
#define SD_END() sd_io_end()
#elif defined(U2T_FAIL_TEST)   /* test build: the card is busy on every Nth call, like the Disc while it scans */
static int sd_test_begin(void){ static int n; return (++n % U2T_FAIL_TEST) != 0; }
#define SD_BEGIN() sd_test_begin()
#define SD_END() ((void)0)
#else
#define SD_BEGIN() 1
#define SD_END() ((void)0)
#endif

static char g_eb[112]; static const char *g_err = "";
const char *u2t_err(void){ return g_err; }
/* every refusal names the file or key that failed, and the number it broke, so an artist can fix it without asking */
static int fail(const char *fmt, ...){ va_list ap; va_start(ap, fmt); vsnprintf(g_eb, sizeof g_eb, fmt, ap); va_end(ap); g_err = g_eb; return -1; }

/* ---- a deliberately small JSON reader: objects of objects, strings, numbers, true/false/null. Arrays and anything deeper than 2 levels are refused.
 * It produces flat (path, text) pairs ("colors.bg" -> "#0e0f13"); nothing is executed or allocated beyond the stack. */
#define KV_MAX 48
typedef struct { char k[40], v[72]; } kv_t;
typedef struct { const char *s, *e; kv_t kv[KV_MAX]; int n; const char *why; } jp_t;   /* why: the reason the reader stopped, so a refusal says what to change */
static void jws(jp_t *p){ while(p->s < p->e && (*p->s == ' ' || *p->s == '\t' || *p->s == '\n' || *p->s == '\r')) p->s++; }
static int jstr(jp_t *p, char *out, size_t cap){
    if(p->s >= p->e || *p->s != '"') return -1; p->s++; size_t n = 0;
    while(p->s < p->e && *p->s != '"'){
        unsigned char ch = (unsigned char)*p->s++;
        if(ch < 0x20) return -1;
        if(ch == '\\'){ if(p->s >= p->e) return -1; char x = *p->s++; ch = x == 'n' ? ' ' : x == 't' ? ' ' : (unsigned char)x; if(x == 'u') return -1; }
        if(n + 1 >= cap){ return -2; } out[n++] = (char)ch;   /* -2: too long */
    }
    if(p->s >= p->e) return -1; p->s++; out[n] = 0; return 0;
}
static int jobj(jp_t *p, const char *prefix, int depth){
    if(depth > 2){ p->why = "objects nested more than 2 deep"; return -1; } jws(p); if(p->s >= p->e || *p->s != '{') return -1; p->s++; jws(p);
    if(p->s < p->e && *p->s == '}'){ p->s++; return 0; }
    for(;;){
        char key[40]; jws(p); { int r = jstr(p, key, sizeof key); if(r == -2) p->why = "a key name is longer than 39 characters"; if(r != 0) return -1; } jws(p);
        if(p->s >= p->e || *p->s != ':') return -1; p->s++; jws(p);
        char path[40]; if(snprintf(path, sizeof path, "%s%s%s", prefix, prefix[0] ? "." : "", key) >= (int)sizeof path){ p->why = "a key path is longer than 39 characters"; return -1; }
        if(p->s >= p->e) return -1;
        if(*p->s == '{'){ if(jobj(p, path, depth + 1) != 0) return -1; }
        else if(*p->s == '['){ p->why = "lists are not allowed"; return -1; }
        else {
            char val[72]; size_t n = 0;
            if(*p->s == '"'){ int r = jstr(p, val, sizeof val); if(r == -2) p->why = "a text value is longer than 71 characters (shorten name, author or font.license)"; else if(r != 0) p->why = "a text value has a \\u escape or a control character"; if(r != 0) return -1; }
            else { while(p->s < p->e && (isalnum((unsigned char)*p->s) || *p->s == '-' || *p->s == '+' || *p->s == '.')){ if(n + 1 >= sizeof val) return -1; val[n++] = *p->s++; } val[n] = 0; if(!n) return -1; }
            if(p->n >= KV_MAX){ p->why = "more than 48 values in theme.json"; return -1; }
            snprintf(p->kv[p->n].k, sizeof p->kv[p->n].k, "%s", path); snprintf(p->kv[p->n].v, sizeof p->kv[p->n].v, "%s", val); p->n++;
        }
        jws(p); if(p->s >= p->e) return -1;
        if(*p->s == ','){ p->s++; continue; }
        if(*p->s == '}'){ p->s++; return 0; }
        return -1;
    }
}
static const char *kvget(const jp_t *p, const char *k){ for(int i = 0; i < p->n; i++) if(!strcmp(p->kv[i].k, k)) return p->kv[i].v; return NULL; }
static int hexcol(const char *s, uint32_t *out){
    if(*s == '#') s++; if(strlen(s) != 6) return -1;
    for(int i = 0; i < 6; i++) if(!isxdigit((unsigned char)s[i])) return -1;
    *out = (uint32_t)strtoul(s, NULL, 16); return 0;
}
static float lum(uint32_t c){ float v[3] = { ((c >> 16) & 255) / 255.f, ((c >> 8) & 255) / 255.f, (c & 255) / 255.f }; for(int i = 0; i < 3; i++) v[i] = v[i] <= .03928f ? v[i] / 12.92f : powf((v[i] + .055f) / 1.055f, 2.4f); return .2126f * v[0] + .7152f * v[1] + .0722f * v[2]; }
static float contrast(uint32_t a, uint32_t b){ float x = lum(a), y = lum(b); if(x < y){ float t = x; x = y; y = t; } return (x + .05f) / (y + .05f); }
static int clean_text(const char *s){ for(; *s; s++) if((unsigned char)*s < 0x20) return 0; return 1; }

int u2t_parse(const char *txt, size_t n, u2_theme_t *t){
    static const char *const RN[U2T_NROLE] = { "bg", "row", "surf", "line", "text", "mute", "a1", "a2" };
    jp_t p; p.s = txt; p.e = txt + n; p.n = 0; p.why = NULL; memset(t, 0, sizeof *t); t->depth = 100;
    if(n == 0) return fail("theme.json is empty");
    if(n > U2T_FILE_MAX) return fail("theme.json is %u bytes (max %d)", (unsigned)n, U2T_FILE_MAX);
    if(jobj(&p, "", 0) != 0) return p.why ? fail("theme.json: %s", p.why) : fail("theme.json is not valid JSON (check commas and quotes)");
    jws(&p); if(p.s != p.e) return fail("theme.json has text after the closing brace");
    const char *v;
    t->ver = 1;   /* a theme with no format_version is version 1 by definition */
    if((v = kvget(&p, "format_version"))){ char *e; long fv = strtol(v, &e, 10); if(*e || fv < 1) return fail("theme.json: format_version must be a whole number, 1 or more"); if(fv > U2T_FORMAT) return fail("theme.json: format_version %ld is newer than this player knows (%d): update the player", fv, U2T_FORMAT); t->ver = (int)fv; }
    if((v = kvget(&p, "name"))){ if(!clean_text(v)) return fail("theme.json: name has a control character"); snprintf(t->name, sizeof t->name, "%s", v); }
    if((v = kvget(&p, "author")) && clean_text(v)) snprintf(t->author, sizeof t->author, "%s", v);
    if((v = kvget(&p, "render"))){ if(!strcmp(v, "crisp")) t->crisp = 1; else if(strcmp(v, "smooth")) return fail("theme.json: render must be smooth or crisp"); }
    if((v = kvget(&p, "colors.mode"))){ if(!strcmp(v, "fixed")) t->fixed = 1; else if(strcmp(v, "adaptive")) return fail("theme.json: colors.mode must be fixed or adaptive"); }
    for(int i = 0; i < U2T_NROLE; i++){
        char k[24]; snprintf(k, sizeof k, "colors.%s", RN[i]);
        if((v = kvget(&p, k))){ if(hexcol(v, &t->c[i]) != 0) return fail("theme.json: %s must be #rrggbb", k); t->have[i] = 1; }
    }
    if((v = kvget(&p, "colors.base"))){ if(hexcol(v, &t->base) != 0) return fail("theme.json: colors.base must be #rrggbb"); t->has_base = 1; }
    if((v = kvget(&p, "colors.accent"))){ if(strcmp(v, "auto")){ if(hexcol(v, &t->accent) != 0) return fail("theme.json: colors.accent must be #rrggbb or auto"); t->has_accent = 1; } }
    if((v = kvget(&p, "colors.depth"))){ char *e; long d = strtol(v, &e, 10); if(*e || d < 0 || d > 200) return fail("theme.json: colors.depth must be 0 to 200"); t->depth = (int)d; }
    for(int k = 0; k < 2; k++) t->fbase[k] = t->fgap[k] = t->fspace[k] = -1;
    { const char *cv = kvget(&p, "font.crisp"); t->fcrisp = cv && (!strcmp(cv, "1") || !strcmp(cv, "true")); }   /* a pixel font: its letters are never squeezed */
    if((v = kvget(&p, "font.name")) && clean_text(v)) snprintf(t->font_name, sizeof t->font_name, "%s", v);
    if((v = kvget(&p, "font.license")) && clean_text(v)) snprintf(t->font_license, sizeof t->font_license, "%s", v);
    for(int k = 0; k < 2; k++){   /* font.small.base, font.large.gap ...: whole numbers inside the cell */
        static const char *const KN[3] = { "base", "gap", "space" }; const int mx[3] = { k ? U2F_LARGE_H : U2F_SMALL_H, 8, 2 * (k ? U2F_LARGE_W : U2F_SMALL_W) };   /* the letters' row up to the cell's height; a space up to two cells wide */ int16_t *dst[3] = { &t->fbase[k], &t->fgap[k], &t->fspace[k] };
        for(int j = 0; j < 3; j++){ char key[32]; snprintf(key, sizeof key, "font.%s.%s", k ? "large" : "small", KN[j]);
            if((v = kvget(&p, key))){ char *e; long n = strtol(v, &e, 10); if(*e || !*v || n < (j == 2 ? 1 : j == 1 ? 0 : 1) || n > mx[j]) return fail("theme.json: %s must be a whole number up to %d", key, mx[j]); *dst[j] = (int16_t)n; } }
    }
    if(t->fixed && !t->have[U2T_BG]) return fail("theme.json: a fixed theme needs colors.bg");
    {   /* a theme the UI could not be read in is refused here, not left for you to find out by tapping */
        uint32_t bg = t->have[U2T_BG] ? t->c[U2T_BG] : t->has_base ? t->base : 0x0e0f13;
        if(t->have[U2T_TEXT] && contrast(t->c[U2T_TEXT], bg) < 3.f)return fail("theme.json: colors.text is too close to the background (needs 3:1)");
        if(t->have[U2T_MUTE] && contrast(t->c[U2T_MUTE], bg) < 2.f)return fail("theme.json: colors.mute is too close to the background (needs 2:1)");
    }
    return 0;
}

static int id_ok(const char *s){ size_t n = strlen(s); if(!n || n >= sizeof((u2_theme_t *)0)->id) return 0; if(s[0] == '.') return 0; for(; *s; s++) if(!(isalnum((unsigned char)*s) || *s == '-' || *s == '_' || *s == ' ')) return 0; return 1; }
static int read_file(const char *path, char *buf, size_t cap, size_t *n){
    struct stat st; if(lstat(path, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size <= 0 || (size_t)st.st_size > cap) return -1;
    FILE *f = fopen(path, "rb"); if(!f) return -1; size_t r = fread(buf, 1, cap, f); fclose(f); *n = r; return r == (size_t)st.st_size ? 0 : -1;
}
int u2t_load(const char *id, u2_theme_t *t){
    if(!id_ok(id)) return fail("folder name \"%s\" is not allowed (letters, digits, - _ space; max 47)", id);
    char path[160], buf[U2T_FILE_MAX]; size_t n = 0; int rc = -1;
    snprintf(path, sizeof path, "%s/%s/theme.json", U2T_DIR, id);
    if(!SD_BEGIN()){ g_err = "no card"; return -1; }
    if(read_file(path, buf, sizeof buf, &n) == 0) rc = u2t_parse(buf, n, t); else fail("%s has no readable theme.json", id);
    SD_END();
    if(rc == 0){ snprintf(t->id, sizeof t->id, "%s", id); if(!t->name[0]) snprintf(t->name, sizeof t->name, "%s", id); }
    return rc;
}
static int cmp_id(const void *a, const void *b){ return strcasecmp(((const u2_theme_t *)a)->id, ((const u2_theme_t *)b)->id); }
int u2t_scan(u2_theme_t *out, int max){
    if(max > U2T_MAX) max = U2T_MAX;
    if(!SD_BEGIN()) return -1;
    DIR *d = opendir(U2T_DIR); int n = 0;
    if(d){
        struct dirent *e; int seen = 0;
        while((e = readdir(d)) && n < max && seen < 512){
            seen++; if(e->d_name[0] == '.' || !id_ok(e->d_name)) continue;
            char path[200], buf[U2T_FILE_MAX]; size_t len = 0; u2_theme_t t;
            snprintf(path, sizeof path, "%s/%s/theme.json", U2T_DIR, e->d_name);
            if(read_file(path, buf, sizeof buf, &len) != 0){ struct stat ds; char dp[200]; snprintf(dp, sizeof dp, "%s/%s", U2T_DIR, e->d_name); if(lstat(dp, &ds) != 0 || !S_ISDIR(ds.st_mode)) continue; memset(&t, 0, sizeof t); t.bad = 1; snprintf(t.err, sizeof t.err, "%s: no readable theme.json", e->d_name); }   /* a stray file is skipped; a folder is listed so the artist sees it and why */
            else if(u2t_parse(buf, len, &t) != 0){ memset(&t, 0, sizeof t); t.bad = 1; snprintf(t.err, sizeof t.err, "%s", g_err); }
            snprintf(t.id, sizeof t.id, "%s", e->d_name); if(!t.name[0]) snprintf(t.name, sizeof t.name, "%s", t.id);
            out[n++] = t;
        }
        closedir(d);
    }
    SD_END();
    qsort(out, (size_t)n, sizeof *out, cmp_id);
    return n;
}

int u2t_dir(const char *id, char *out, size_t cap){ if(!id_ok(id)) return -1; snprintf(out, cap, "%s/%s", U2T_DIR, id); return 0; }
int u2t_icons_dir(const char *id, char *out, size_t cap){
    struct stat st; if(!id_ok(id)) return -1; snprintf(out, cap, "%s/%s/icons", U2T_DIR, id);
    return (lstat(out, &st) == 0 && S_ISDIR(st.st_mode)) ? 0 : -1;
}
int u2t_atlas_line(const char *ln, u2t_atl_t *e){
    while(*ln == ' ' || *ln == '\t') ln++; if(!*ln || *ln == '\r' || *ln == '#') return 0;
    int k = sscanf(ln, "%19s %d %d %d %d %d %d %d %d", e->nm, &e->x, &e->y, &e->w, &e->h, &e->sl, &e->a, &e->b, &e->bw); if(k < 5) return -1; if(k < 6) e->sl = 0; if(k < 7) e->a = 0; if(k < 8) e->b = 0; if(k < 9) e->bw = 0;
    if(e->sl == U2T_TRIM && (e->a < -400 || e->a > 400 || e->b < -400 || e->b > 400)) return -1;
    return (e->x >= 0 && e->y >= 0 && e->w > 0 && e->h > 0) ? 1 : -1;
}
/* a picture's header against what its slot needs (want: 0 RGB565, 1 ARGB, 2 A8; maxd: biggest side; wantw: exact width or 0; nine: needs a corner size) */
static int chk_img(const char *rel, const char *path, long size, int want, int maxd, int wantw, int nine){
    FILE *f = fopen(path, "rb"); uint8_t hd[12]; if(!f || fread(hd, 1, 12, f) != 12){ if(f) fclose(f); return fail("%s cannot be read", rel); } fclose(f);
    if(memcmp(hd, "U2IM", 4)) return fail("%s is not a U2IM picture (use the designer or u2im.py)", rel);
    int w = hd[4] | hd[5] << 8, h = hd[6] | hd[7] << 8, fmt = hd[8], bpp = fmt == 0 ? 2 : fmt == 1 ? 4 : fmt == 2 ? 1 : 0;
    if(!bpp) return fail("%s: unknown pixel format %d", rel, fmt);
    if(want == -1 ? (fmt != 0 && fmt != 2) : fmt != want) return fail("%s must be %s, it is %s", rel, want == 0 ? "RGB565" : want == 1 ? "ARGB" : "A8 (mask)", fmt == 0 ? "RGB565" : fmt == 1 ? "ARGB" : "A8");
    if(w < 1 || h < 1 || w > maxd || h > maxd) return fail("%s is %dx%d (each side 1 to %d)", rel, w, h, maxd);
    if(size != 12 + (long)w * h * bpp) return fail("%s: %ld bytes, but %dx%d needs %ld", rel, size, w, h, 12 + (long)w * h * bpp);
    if(wantw && hd[9] == U2T_TRIM && !nine){ if(w > wantw * 4 + 1 || h > wantw * 4 + 1) return fail("%s is %dx%d: a piece may be drawn out to 4x its size (%d px)", rel, w, h, wantw * 4); }
    else if(wantw && w != wantw) return fail("%s is %d px wide but its name says %d", rel, w, wantw);
    if(nine && (hd[9] < 1 || hd[9] * 2 >= w || hd[9] * 2 >= h)) return fail("%s: corner size %d does not fit a %dx%d picture", rel, hd[9], w, h);
    return 0;
}
static int ends(const char *s, const char *suf){ size_t a = strlen(s), b = strlen(suf); return a >= b && !strcmp(s + a - b, suf); }
/* what a downloaded theme may contain. Nothing here runs: a theme is a small JSON file, pictures in the U2IM format, and an optional atlas. These limits are for the folder
 * that a zip unpacked into: only plain files, a bounded count, a bounded size. Every refusal names the file and the number (see THEME_FORMAT.md). */
int u2t_audit(const char *id){
    if(!id_ok(id)) return fail("folder name \"%s\" is not allowed", id);
    char root[160]; snprintf(root, sizeof root, "%s/%s", U2T_DIR, id);
    if(!SD_BEGIN()) return fail("no card");
    long total = 0; int rc = 0, n = 0, have_at = 0, have_atx = 0; DIR *d = opendir(root); struct dirent *e;
    if(!d){ SD_END(); return fail("cannot open %s", id); }
    while(rc == 0 && (e = readdir(d))){
        if(!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        if(++n > U2T_ROOT_ENTRIES){ rc = fail("more than %d files in the theme folder", U2T_ROOT_ENTRIES); break; }
        char p[240]; struct stat st; snprintf(p, sizeof p, "%s/%s", root, e->d_name);
        if(lstat(p, &st) != 0){ rc = fail("%s is unreadable", e->d_name); break; }
        if(S_ISREG(st.st_mode)){
            long cap = !strcmp(e->d_name, "atlas.u2i") ? U2T_ATLAS_CAP : (!strncmp(e->d_name, "bg", 2) && ends(e->d_name, ".u2i")) ? U2T_BACKDROP_CAP : U2T_FILE_CAP;
            if(st.st_size > cap){ rc = fail("%s is %ld KB (max %ld KB)", e->d_name, (long)((st.st_size + 1023) / 1024), cap / 1024); break; }
            total += st.st_size;
            if(!strcmp(e->d_name, "bg.u2i")) rc = chk_img("bg.u2i", p, st.st_size, -1, 360, 0, 0);
            else if(!strncmp(e->d_name, "bg_", 3) && ends(e->d_name, ".u2i")){   /* a backdrop for one screen */
                char nm[24]; size_t L = strlen(e->d_name) - 7; int ok = 0; if(L > 0 && L < sizeof nm){ memcpy(nm, e->d_name + 3, L); nm[L] = 0; const char *s = U2T_SCREENS; size_t nl = strlen(nm); while(*s){ const char *q = strchr(s, ' '); size_t w = q ? (size_t)(q - s) : strlen(s); if(w == nl && !strncmp(s, nm, w)) ok = 1; s += w + (q ? 1 : 0); } }
                if(!ok) rc = fail("%s: no such screen (use bg_ then one of: " U2T_SCREENS ")", e->d_name); else rc = chk_img(e->d_name, p, st.st_size, -1, 360, 0, 0); }
            else if(!strncmp(e->d_name, "font_", 5) && ends(e->d_name, ".u2i")){   /* a glyph sheet page: font_<s|l>_<a|b>.u2i, A8, exactly 12 x 8 cells */
                const char *n = e->d_name; int ok = strlen(n) == 12 && (n[5] == 's' || n[5] == 'l') && n[6] == '_' && (n[7] == 'a' || n[7] == 'b');
                if(!ok) rc = fail("%s: glyph pages are font_s_a, font_s_b, font_l_a, font_l_b (.u2i)", n);
                else { int L = n[5] == 'l'; int cw = L ? U2F_LARGE_W : U2F_SMALL_W, chh = L ? U2F_LARGE_H : U2F_SMALL_H, need_w = U2F_COLS * cw, need_h = U2F_ROWS * chh; FILE *ff = fopen(p, "rb"); uint8_t hd[12];
                    if(!ff || fread(hd, 1, 12, ff) != 12){ if(ff) fclose(ff); rc = fail("%s cannot be read", n); } else { fclose(ff);
                        rc = chk_img(n, p, st.st_size, 2, 360, 0, 0);
                        if(rc == 0 && ((hd[4] | hd[5] << 8) != need_w || (hd[6] | hd[7] << 8) != need_h)) rc = fail("%s is %dx%d: a %s glyph page is %dx%d (%d x %d cells of %dx%d)", n, hd[4] | hd[5] << 8, hd[6] | hd[7] << 8, L ? "large" : "small", need_w, need_h, U2F_COLS, U2F_ROWS, cw, chh); } } }
            else if(!strncmp(e->d_name, "mask_", 5) && ends(e->d_name, ".u2i")) rc = chk_img(e->d_name, p, st.st_size, 2, 360, 0, 0);
            else if(!strcmp(e->d_name, "atlas.u2i")){ have_at = 1; rc = chk_img("atlas.u2i", p, st.st_size, 1, 320, 0, 0); }
            else if(!strcmp(e->d_name, "atlas.txt")) have_atx = 1;
            else if(!strcmp(e->d_name, "theme.json") && st.st_size > U2T_FILE_MAX) rc = fail("theme.json is %ld bytes (max %d)", (long)st.st_size, U2T_FILE_MAX);
        }
        else if(S_ISDIR(st.st_mode) && !strcmp(e->d_name, "icons")){
            DIR *di = opendir(p); struct dirent *f; int m = 0; if(!di){ rc = fail("cannot open the icons folder"); break; }
            while(rc == 0 && (f = readdir(di))){
                if(!strcmp(f->d_name, ".") || !strcmp(f->d_name, "..")) continue;
                char q[300], rel[96]; struct stat s2; snprintf(rel, sizeof rel, "icons/%s", f->d_name);
                if(++m > U2T_ICON_ENTRIES){ rc = fail("more than %d files in icons/", U2T_ICON_ENTRIES); break; }
                snprintf(q, sizeof q, "%s/%s", p, f->d_name);
                if(lstat(q, &s2) != 0 || !S_ISREG(s2.st_mode)){ rc = fail("%s is not a plain file (no folders or links)", rel); break; }
                if(s2.st_size > U2T_FILE_CAP){ rc = fail("%s is %ld KB (max %d KB)", rel, (long)((s2.st_size + 1023) / 1024), U2T_FILE_CAP / 1024); break; }
                total += s2.st_size;
                if(ends(f->d_name, ".u2i")){
                    if(!strncmp(f->d_name, "nine_", 5)) rc = chk_img(rel, q, s2.st_size, 1, 360, 0, 1);
                    else { const char *us = strrchr(f->d_name, '_'); int w = us ? atoi(us + 1) : 0; if(w < 1) rc = fail("%s: the name must end _<width>.u2i, like play_88.u2i", rel); else rc = chk_img(rel, q, s2.st_size, 1, 360, w, 0); }
                }
            }
            closedir(di);
        } else { rc = fail("%s: only plain files and an icons folder are allowed", e->d_name); break; }
        if(rc == 0 && total > U2T_TOTAL_CAP) rc = fail("the theme is %ld KB (max %d KB)", total / 1024, U2T_TOTAL_CAP / 1024);
    }
    closedir(d);
    if(rc == 0 && have_atx != have_at) rc = fail(have_atx ? "atlas.txt needs an atlas.u2i beside it" : "atlas.u2i needs an atlas.txt beside it");
    if(rc == 0 && have_at){   /* every line of the atlas index must be well formed and inside the sheet */
        char ap[240], tx[4096]; snprintf(ap, sizeof ap, "%s/atlas.txt", root); size_t len = 0; int W = 0, H = 0;
        if(read_file(ap, tx, sizeof tx - 1, &len) != 0) rc = fail("atlas.txt must be 1 byte to %d bytes", (int)sizeof tx - 1);
        else { tx[len] = 0; snprintf(ap, sizeof ap, "%s/atlas.u2i", root); FILE *f = fopen(ap, "rb"); uint8_t hd[12]; if(f && fread(hd, 1, 12, f) == 12){ W = hd[4] | hd[5] << 8; H = hd[6] | hd[7] << 8; } if(f) fclose(f);
            int line = 0; for(char *ln = tx; ln && *ln && rc == 0;){ char *nx = strchr(ln, '\n'); if(nx) *nx++ = 0; line++; u2t_atl_t a; int r = u2t_atlas_line(ln, &a);
                if(r < 0) rc = fail("atlas.txt line %d: expected  name x y w h [slice]", line);
                else if(r > 0 && (a.x + a.w > W || a.y + a.h > H)) rc = fail("atlas.txt line %d: %s is outside the %dx%d sheet", line, a.nm, W, H);
                else if(r > 0 && !strncmp(a.nm, "nine_", 5) && (a.sl < 1 || a.a < 0 || a.a > 127 || a.sl * 2 >= a.w || a.sl * 2 >= a.h)) rc = fail("atlas.txt line %d: %s needs a corner size under half its width and height", line, a.nm);
                ln = nx; } }
    }
    SD_END(); return rc;
}
int u2t_card_begin(void){ return SD_BEGIN(); }
void u2t_card_end(void){ SD_END(); }
int u2t_preview_path(const char *id, char *out, size_t cap){
    struct stat st; if(!id_ok(id)) return -1;
    snprintf(out, cap, "%s/%s/preview.jpg", U2T_DIR, id);
    return (lstat(out, &st) == 0 && S_ISREG(st.st_mode) && st.st_size > 0 && st.st_size <= U2T_FILE_CAP) ? 0 : -1;
}

/* the kept theme: "<id>\n<json>" written to a temp file and renamed, so a cut power never leaves half a theme */
int u2t_keep(const u2_theme_t *t){
    if(!t){ return remove(U2T_CUR) == 0 || errno == ENOENT ? 0 : -1; }
    char path[160], buf[U2T_FILE_MAX], tmp[180]; size_t n = 0; snprintf(path, sizeof path, "%s/%s/theme.json", U2T_DIR, t->id);
    if(!SD_BEGIN()) return -1; int rc = read_file(path, buf, sizeof buf, &n); SD_END(); if(rc != 0) return -1;
    snprintf(tmp, sizeof tmp, "%s.tmp", U2T_CUR); FILE *f = fopen(tmp, "wb"); if(!f) return -1;
    int ok = fprintf(f, "%s\n", t->id) > 0 && fwrite(buf, 1, n, f) == n; if(fclose(f) != 0) ok = 0;
    if(!ok){ remove(tmp); return -1; } return rename(tmp, U2T_CUR) == 0 ? 0 : -1;
}
int u2t_kept(u2_theme_t *t){
    char buf[U2T_FILE_MAX + 64]; size_t n = 0; if(read_file(U2T_CUR, buf, sizeof buf, &n) != 0) return 0;
    char *nl = memchr(buf, '\n', n); if(!nl) return 0; *nl = 0; if(!id_ok(buf)) return 0;
    char id[48]; snprintf(id, sizeof id, "%s", buf);
    if(u2t_parse(nl + 1, n - (size_t)(nl + 1 - buf), t) != 0) return 0;
    snprintf(t->id, sizeof t->id, "%s", id); if(!t->name[0]) snprintf(t->name, sizeof t->name, "%s", id); return 1;
}
