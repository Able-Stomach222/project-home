/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 diskOS contributors */
#include <math.h>
#include <ctype.h>
#include <stdarg.h>
#include <sys/stat.h>
#include <stdlib.h>
#include "ui2.h"
#include "ui2_banner.h"
#include "ui2_palette.h"
#include "ui2_rim.h"
#include "artcache.h"
#include "art.h"
#include "sdio.h"
#include "screens.h"
#include "musicdb.h"
#include "credits.h"
#include "ipc.h"
#include "power.h"
#include "config.h"
#include "ui2_tx_hw.h"
#include "ui2_score.h"
int ui_screen_backlight_on(void);   /* main.c: the panel is lit */
extern void modes_open(void);
#include "theme.h"
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "ui2_nowrite.h"
int u2dev_enabled(void){ static int v = -1; if(v < 0){ v = access("/usr/data/ui2_off", F_OK) != 0; fprintf(stderr, "ui2: %s (flag /usr/data/ui2_off %s)\n", v ? "ON" : "OFF - stock screens", v ? "absent" : "present"); fflush(stderr); } return v; }

/* Device adapter for ui2: reads the library / player state into u2_data and maps the widgets' actions onto the
 * existing firmware (screens, transport, the old library drill-downs). */
#define HUB_ALB 600
#define HUB_ART 600
#define HUB_SNG 4096   /* the songs the screens hold: raised from 400 (a 2,000-song library showed only its first 400); each costs ~0.9 KB, touched only for songs that exist */
static char  alb_name[HUB_ALB][MDB_STR], alb_art[HUB_ALB][MDB_STR];
static int   alb_cnt[HUB_ALB], alb_dur[HUB_ALB];   /* alb_dur: an album's total length in seconds, from the whole library */
static char  alb_g[HUB_ALB + 1][360];
static char  sng_g[HUB_SNG][360];   /* per-song cover gradient + path (see the song list build) */
static u2_album  ALB[HUB_ALB];
static char  art_name[HUB_ART][MDB_STR]; static char art_gb[HUB_ART][360]; static const char *art_gp[HUB_ART];
static u2_artist ART[HUB_ART];
static char  sng_t[HUB_SNG][MDB_STR], sng_a[HUB_SNG][MDB_STR], sng_al[HUB_SNG][MDB_STR]; static int sng_id[HUB_SNG];
#define QB (HUB_SNG + 1)
#define QMAX 40
#define OVB (HUB_SNG + 1 + QMAX + 1)   /* queue-only song slots: a queued song the library cache (the first HUB_SNG songs) does not hold still gets a row */
#define OVN 300
static u2_song SNG[OVB + OVN];
static int ov_id[OVN], ov_ok[OVN], ov_next; static char ov_t[OVN][MDB_STR], ov_a[OVN][MDB_STR], ov_al[OVN][MDB_STR], ov_g[OVN][360];
static mdb_qrow_t QR[QMAX + 1]; static char QG[QMAX + 1][360]; static char QALB[MDB_STR]; static int QN;
static u2_dial DIAL[HUB_SNG + HUB_ALB];
#define HUB_GEN 48
static char gen_name[HUB_GEN][MDB_STR]; static const char *gen_p[HUB_GEN]; static int gen_cnt[HUB_GEN];
static char now_title[160], now_artist[160], now_album[MDB_STR], now_g[360];
static u2_data DATA;
static tx_t TX;   /* the transport: the one writer to the player */
extern int ui_local_pcm_paused(void); extern int ui_local_pcm_running(void); extern int ui_play_pending(void);
extern int u2_scrubbing(void);

static unsigned hash(const char *s){ unsigned h = 2166136261u; while(*s){ h ^= (unsigned char)*s++; h *= 16777619u; } return h; }
/* a stable, quiet colour for a name when the cover colour is unknown */
static uint32_t name_rgb(const char *s){
    unsigned h = hash(s); int r = 70 + (h & 63), g = 70 + ((h >> 6) & 63), b = 90 + ((h >> 12) & 63);
    return (uint32_t)(r << 16 | g << 8 | b);
}
static uint32_t darker(uint32_t c){ return ((((c >> 16) & 255) * 40 / 100) << 16) | ((((c >> 8) & 255) * 40 / 100) << 8) | ((c & 255) * 45 / 100); }
static void mkg(char *out, uint32_t c, const char *path){ snprintf(out, 360, "linear-gradient(135deg,#%06x,#%06x)%s%s", (unsigned)(c & 0xffffff), (unsigned)(darker(c) & 0xffffff), path && path[0] ? "\x01" : "", path && path[0] ? path : ""); }
/* ---- artist pictures from the web (Deezer's public artist search), cached under /usr/data/artist_pics ----
 * Asked for only when an artist page opens, one artist at a time, in a thread. `touch /usr/data/artpic_off` turns it off.
 * Without a picture (offline, no exact name match) the artist keeps showing its first album's cover. */
#include <pthread.h>
#include <dirent.h>
#define ARTPIC_DIR "/usr/data/artist_wiki"
#define AP_UA "project-home/0.1 (https://github.com/Able-Stomach222/project-home)"   /* Wikimedia and MusicBrainz both ask for a User-Agent that says who is calling */
static char art_pic[HUB_ART];   /* 0 not tried, 1 fetching, 2 have it, 3 failed */
static volatile int g_ap_busy, g_ap_done = -1; static char g_ap_name[MDB_STR]; static int g_ap_idx;
static lv_timer_t *g_ap_tm; static volatile int g_ap_net; static uint32_t g_ap_cool;   /* g_ap_net: the last lookup got no answer at all (busy server / no network): try again later, not never */
static uint32_t ap_hash(const char *s){ uint32_t h = 2166136261u; for(; *s; s++){ h ^= (unsigned char)*s; h *= 16777619u; } return h; }
static void ap_file(const char *name, char *out, int cap){ snprintf(out, cap, ARTPIC_DIR "/%08x.jpg", (unsigned)ap_hash(name)); }
static int artpic_have(const char *name, char *out, int cap){ ap_file(name, out, cap); FILE *f = fopen(out, "rb"); if(!f) return 0; fseek(f, 0, SEEK_END); long n = ftell(f); fclose(f); char cv[600]; return n > 2000 && artcache_cover_path(out, cv, sizeof cv) == 0; }   /* the picture counts only once its 148px cover is in the cache: the readers go through the cache, not the file */
static void ap_enc(const char *s, char *o, int cap){ int n = 0; for(; *s && n + 4 < cap; s++){ unsigned char c = (unsigned char)*s; if(isalnum(c)) o[n++] = (char)c; else n += snprintf(o + n, cap - n, "%%%02X", c); } o[n] = 0; }
static int ap_hex(int c){ return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }
/* a JSON string at p (just past the opening quote) -> out, unescaping \/ \" \\ and \uXXXX; returns the end pointer or NULL */
static const char *ap_jstr(const char *p, char *out, int cap){
    int n = 0;
    while(*p && *p != '"'){
        unsigned c = (unsigned char)*p++;
        if(c == '\\'){ char e = *p++; if(e == 'u'){ int v = 0; for(int k = 0; k < 4; k++){ int h = ap_hex(p[k]); if(h < 0) return NULL; v = v * 16 + h; } p += 4; if(v < 0x80) c = (unsigned)v; else if(v < 0x800){ if(n + 2 < cap){ out[n++] = (char)(0xC0 | v >> 6); out[n++] = (char)(0x80 | (v & 63)); } continue; } else { if(n + 3 < cap){ out[n++] = (char)(0xE0 | v >> 12); out[n++] = (char)(0x80 | (v >> 6 & 63)); out[n++] = (char)(0x80 | (v & 63)); } continue; } } else c = (unsigned char)e; }
        if(n + 1 < cap) out[n++] = (char)c;
    }
    out[n] = 0; return *p == '"' ? p : NULL;
}
static int ap_ieq(const char *a, const char *b){ for(; *a && *b; a++, b++) if(tolower((unsigned char)*a) != tolower((unsigned char)*b)) return 0; return !*a && !*b; }

/* the artist's own files, in the folder named after them (Music/Artist/Album/track -> Music/Artist): artist.jpg|png is the portrait, banner.jpg|png a wide picture for the top of their page */
static char art_lpic[HUB_ART][300], art_lban[HUB_ART][300];
static int ap_isimg(const char *n, const char *stem){ size_t l = strlen(stem); if(strncasecmp(n, stem, l)) return 0; const char *e = n + l; return !strcasecmp(e, ".jpg") || !strcasecmp(e, ".jpeg") || !strcasecmp(e, ".png"); }
static void ap_local_find(int i, const char *song_path){
    art_lpic[i][0] = art_lban[i][0] = 0; if(!song_path || !song_path[0]) return;
    char d[300]; snprintf(d, sizeof d, "%s", song_path);
    for(int up = 0; up < 2; up++){
        char *sl = strrchr(d, '/'); if(!sl || sl == d) return; *sl = 0;
        const char *bn = strrchr(d, '/'); bn = bn ? bn + 1 : d;
        if(!ap_ieq(bn, art_name[i])) continue;
        DIR *dr = opendir(d); if(!dr) return; struct dirent *de;
        while((de = readdir(dr)) != NULL){
            char fp[300]; if(strlen(d) + strlen(de->d_name) + 2 >= sizeof fp) continue; snprintf(fp, sizeof fp, "%s/%s", d, de->d_name);
            if(!art_lpic[i][0] && ap_isimg(de->d_name, "artist")) snprintf(art_lpic[i], sizeof art_lpic[i], "%s", fp);
            else if(!art_lban[i][0] && ap_isimg(de->d_name, "banner")) snprintf(art_lban[i], sizeof art_lban[i], "%s", fp);
        }
        closedir(dr); return;
    }
}
static int ap_pic_path(int i, char *out, int cap){   /* the portrait to show: their own file once its cover is cached, else the web photo's */
    char cv[600]; if(art_lpic[i][0] && artcache_cover_path(art_lpic[i], cv, sizeof cv) == 0){ snprintf(out, cap, "%s", art_lpic[i]); return 1; }
    return artpic_have(art_name[i], out, cap);
}
static int ap_sleep_ms(int ms){ struct timespec ts = { ms / 1000, (ms % 1000) * 1000000L }; return nanosleep(&ts, NULL); }
static int ap_get_(const char *url, char *buf, int cap); static int ap_sleep_ms(int ms);
static int ap_get(const char *url, char *buf, int cap){
    int n = ap_get_(url, buf, cap);
    if(n < 40 || strstr(buf, "\"error\"")){ ap_sleep_ms(2500); n = ap_get_(url, buf, cap); }   /* a busy server answers nothing or an error: one more try */
    return n;
}
static int ap_get_(const char *url, char *buf, int cap){   /* url is built from encoded parts only; the reply is NUL-terminated */
    char cmd[600]; snprintf(cmd, sizeof cmd, "wget -qO- -T 12 -U '" AP_UA "' '%s' 2>/dev/null", url);
    FILE *f = popen(cmd, "r"); int n = 0; if(f){ n = (int)fread(buf, 1, cap - 1, f); pclose(f); } buf[n > 0 ? n : 0] = 0; return n;
}
static void ap_strip_tags(const char *s, char *o, int cap){ int n = 0, in = 0; for(; *s && n + 1 < cap; s++){ if(*s == '<') in = 1; else if(*s == '>') in = 0; else if(!in) o[n++] = *s; } o[n] = 0; }
/* the open photo of an artist: MusicBrainz (artist -> Wikidata item), Wikidata (its image), Commons (the file and its licence).
 * Fills url (a 500 px thumbnail) and credit ("Photo: author, licence, Wikimedia Commons"). Only free licences are taken. */
static int ap_wiki_find(const char *name, char *url, int ucap, char *credit, int ccap){
    static char r[24576]; char enc[240], u[420], mbid[48] = "", q[24] = "", file[200] = "", fenc[320];
    ap_enc(name, enc, sizeof enc);
    snprintf(u, sizeof u, "https://musicbrainz.org/ws/2/artist/?query=artist:%%22%s%%22&limit=5&fmt=json", enc);
    if(ap_get(u, r, sizeof r) <= 0) g_ap_net = 1;
    for(const char *p = r; (p = strstr(p, "{\"id\":\"")) != NULL; ){   /* the first hit whose name is exactly the artist's (a lookalike never counts) */
        const char *id = p + 7; p = id; if(strlen(id) < 36 || id[36] != '"') continue;
        const char *sc = strstr(p, "\"score\":"); const char *nm = sc ? strstr(sc, "\"name\":\"") : NULL; if(!nm) break;
        char an[160]; if(!ap_jstr(nm + 8, an, sizeof an)) continue;
        if(atoi(sc + 8) >= 90 && ap_ieq(an, name)){ memcpy(mbid, id, 36); mbid[36] = 0; break; }
    }
    
    if(!mbid[0]) return 0; for(const char *c = mbid; *c; c++) if(!(isxdigit((unsigned char)*c) || *c == '-')) return 0;
    ap_sleep_ms(1100);   /* MusicBrainz allows about one request a second */
    snprintf(u, sizeof u, "https://musicbrainz.org/ws/2/artist/%s?inc=url-rels&fmt=json", mbid); ap_get(u, r, sizeof r);
    { const char *w = strstr(r, "wikidata.org/wiki/Q"); if(w){ w += 18; int n = 0; while(n < 20 && (w[n] == 'Q' || isdigit((unsigned char)w[n]))){ q[n] = w[n]; n++; } q[n] = 0; } }
    if(strlen(q) < 2) return 0;
    snprintf(u, sizeof u, "https://www.wikidata.org/w/api.php?action=wbgetclaims&entity=%s&property=P18&format=json", q); ap_get(u, r, sizeof r);
    { const char *v = strstr(r, "\"datavalue\":{\"value\":\""); if(v && !ap_jstr(v + 22, file, sizeof file)) file[0] = 0; }
    if(!file[0]) return 0;
    for(char *c = file; *c; c++) if(*c == ' ') *c = '_';
    ap_enc(file, fenc, sizeof fenc);
    snprintf(u, sizeof u, "https://commons.wikimedia.org/w/api.php?action=query&titles=File:%s&prop=imageinfo&iiprop=extmetadata&format=json", fenc); ap_get(u, r, sizeof r);
    char lic[80] = "", who[120] = "";
    { const char *l = strstr(r, "\"LicenseShortName\":{\"value\":\""); if(l && !ap_jstr(l + 29, lic, sizeof lic)) lic[0] = 0; }
    { const char *a = strstr(r, "\"Artist\":{\"value\":\""); char raw[300]; if(a && ap_jstr(a + 19, raw, sizeof raw)) ap_strip_tags(raw, who, sizeof who); }
    
    if(!(!strncmp(lic, "CC", 2) || !strncasecmp(lic, "Public domain", 13) || !strncmp(lic, "PD", 2))) return 0;   /* free licences only */
    if(!who[0]) snprintf(who, sizeof who, "%s", "unknown author");
    snprintf(credit, ccap, "Photo: %s, %s, Wikimedia Commons", who, lic);
    snprintf(url, ucap, "https://commons.wikimedia.org/wiki/Special:FilePath/%s?width=500", fenc);
    return 1;
}
static void *artpic_thread(void *arg){
    (void)arg; char cmd[420], url[420] = "", dst[96], tmp[112], credit[260] = "";
    g_ap_net = 0;
    if(art_lpic[g_ap_idx][0]){   /* their own artist.jpg / .png: made into the same cached cover, no web at all */
        char c[112], t[112], b[112]; unsigned hh = (unsigned)ap_hash(art_lpic[g_ap_idx]);
        snprintf(c, sizeof c, "/tmp/.apic_%u_c.bmp", hh); snprintf(t, sizeof t, "/tmp/.apic_%u_t.bmp", hh); snprintf(b, sizeof b, "/tmp/.apic_%u_b.bmp", hh);
        char sq[112]; snprintf(sq, sizeof sq, "/tmp/.apic_%u_sq.jpg", hh);
        const char *srcp = u2_crop_square_jpeg(art_lpic[g_ap_idx], sq, 400) == 0 ? sq : art_lpic[g_ap_idx];   /* cropped, not squeezed */
        int r = art_make_all(srcp, c, t, b); unlink(sq); if(r == 0) artcache_put(art_lpic[g_ap_idx], c, t, b); unlink(c); unlink(t); unlink(b);
        char cv[600]; int cr = r == 0 ? artcache_cover_path(art_lpic[g_ap_idx], cv, sizeof cv) : -9; 
        if(r == 0 && cr == 0){ g_ap_done = g_ap_idx; g_ap_busy = 0; return NULL; }
    }
    (void)ap_wiki_find(g_ap_name, url, sizeof url, credit, sizeof credit);
    
    int ok = 0;
    if(!strncmp(url, "https://", 8) && strlen(url) > 12){
        ok = 1; for(const char *c = url; *c; c++) if(!(isalnum((unsigned char)*c) || strchr("/._:-%?=", *c))) ok = 0;   /* it goes into a shell command: plain URL characters only */
    }
    if(ok){
        mkdir(ARTPIC_DIR, 0755); ap_file(g_ap_name, dst, sizeof dst); snprintf(tmp, sizeof tmp, "%s.tmp", dst);
        snprintf(cmd, sizeof cmd, "wget -qO '%s' -T 20 -U '" AP_UA "' '%s' 2>/dev/null", tmp, url); (void)!system(cmd);
        FILE *g = fopen(tmp, "rb"); unsigned char hd[2] = { 0, 0 }; long sz = 0;
        if(g){ if(fread(hd, 1, 2, g) == 2){ fseek(g, 0, SEEK_END); sz = ftell(g); } fclose(g); }
        
        if(sz > 2000 && ((hd[0] == 0xFF && hd[1] == 0xD8) || (hd[0] == 0x89 && hd[1] == 0x50)) && rename(tmp, dst) == 0){
            { char sq[120]; snprintf(sq, sizeof sq, "%s.sq", dst); if(u2_crop_square_jpeg(dst, sq, 400) == 0) rename(sq, dst); else unlink(sq); }   /* the photo, centre-cropped to a square, never squashed */
            char c[112], t[112], b[112]; snprintf(c, sizeof c, "/tmp/.apic_%u_c.bmp", (unsigned)ap_hash(dst)); snprintf(t, sizeof t, "/tmp/.apic_%u_t.bmp", (unsigned)ap_hash(dst)); snprintf(b, sizeof b, "/tmp/.apic_%u_b.bmp", (unsigned)ap_hash(dst));
            int r = art_make_all(dst, c, t, b);   /* the same decoder the album covers use; its result goes into the same cache */
            if(r == 0) artcache_put(dst, c, t, b);
            unlink(c); unlink(t); unlink(b);
            char cv[600]; int cr = r == 0 ? artcache_cover_path(dst, cv, sizeof cv) : -9; 
            if(r == 0 && cr == 0){
                if(credit[0]){ char cf[112]; snprintf(cf, sizeof cf, "%.*s.txt", (int)strlen(dst) - 4, dst); FILE *w = fopen(cf, "w"); if(w){ fputs(credit, w); fclose(w); } }   /* the credit travels with the picture */
                g_ap_done = g_ap_idx; g_ap_busy = 0; return NULL; }
            unlink(dst);
        }
        unlink(tmp);
    }
    g_ap_done = -2 - g_ap_idx; g_ap_busy = 0; return NULL;   /* failed: -2 - idx */
}
static void artpic_poll(lv_timer_t *t){
    int d = g_ap_done; if(d == -1){ if(!g_ap_busy) lv_timer_delete(t), g_ap_tm = NULL; return; }
    g_ap_done = -1; lv_timer_delete(t); g_ap_tm = NULL;
    if(d >= 0){
        art_pic[d] = 2; char pp[300]; if(ap_pic_path(d, pp, sizeof pp)){ mkg(art_gb[d], name_rgb(art_name[d]), pp); art_gp[d] = art_gb[d]; ART[d].g = art_gb[d]; }
        if(u2_artist_open_idx() == d) u2_retheme(1);
    } else { art_pic[-2 - d] = g_ap_net ? 0 : 3; if(g_ap_net) g_ap_cool = lv_tick_get() + 120000; }   /* no answer from the servers: wait two minutes, then ask again */
}
static void artpic_request(int i){
    if(u2_saver() || lv_tick_get() < g_ap_cool) return;   /* low battery, or the servers just refused us: not now */
    if(i < 0 || i >= HUB_ART || art_pic[i] || g_ap_busy || access("/usr/data/artpic_off", F_OK) == 0 || !art_name[i][0]) return;
    snprintf(g_ap_name, sizeof g_ap_name, "%s", art_name[i]); g_ap_idx = i; g_ap_done = -1; g_ap_busy = 1; art_pic[i] = 1;
    pthread_t th; if(pthread_create(&th, NULL, artpic_thread, NULL) != 0){ g_ap_busy = 0; art_pic[i] = 0; return; }
    pthread_detach(th); if(!g_ap_tm) g_ap_tm = lv_timer_create(artpic_poll, 600, NULL);
}
static lv_timer_t *g_ap_bg; static int g_ap_cur;
static void artpic_bg(lv_timer_t *t){   /* one artist every 20 s, in the background, so a page already has its picture when it opens */
    (void)t; if(u2_saver() || lv_tick_get() < g_ap_cool) return; if(g_ap_busy || g_ap_tm || access("/usr/data/artpic_off", F_OK) == 0) return;
    int m = DATA.n_artists < HUB_ART ? DATA.n_artists : HUB_ART;
    for(int k = 0; k < m; k++){ int i = (g_ap_cur + k) % m; if(!art_pic[i] && art_name[i][0]){ g_ap_cur = i + 1; artpic_request(i); return; } }
}

static uint32_t acc_for_id(int id, const char *fallback_name, char *path_out, int cap){
    char p[256]; int rgb = 0; if(path_out) path_out[0] = 0;
    if(id > 0 && mdb_song_path(id, p, sizeof p) > 0 && p[0]){ rgb = mdb_song_accent(p); if(path_out) snprintf(path_out, cap, "%s", p); }
    return rgb > 0 ? (uint32_t)rgb : name_rgb(fallback_name);
}
static int batt_pct(void){
    int v = -1; FILE *f = fopen("/sys/class/power_supply/cw221X-bat/capacity", "r");
    if(f){ if(fscanf(f, "%d", &v) != 1) v = -1; fclose(f); }
    return v < 0 ? -1 : v > 100 ? 100 : v;   /* -1 = the gauge could not be read: the island shows "--", never a made-up level */
}
/* 148x148 cover (ARGB8888, top-down) for a track path from the shared cover cache, or NULL while it is not cached yet */
#define CC_N 14
static struct { char path[300]; uint32_t *px; unsigned age; } CC[CC_N]; static unsigned cc_clock;
const uint32_t *u2dev_cover(const char *path){
    if(!path || !path[0]) return NULL;
    for(int i = 0; i < CC_N; i++) if(CC[i].px && !strcmp(CC[i].path, path)){ CC[i].age = ++cc_clock; return CC[i].px; }
    char cov[600]; if(artcache_cover_path(path, cov, sizeof cov) != 0) return NULL;
    if(!sd_io_begin()) return NULL;
    uint32_t *px = malloc(148 * 148 * 4); int ok = 0;
    FILE *f = px ? fopen(cov, "rb") : NULL;
    if(f){
        uint8_t hdr[54];
        if(fread(hdr, 1, 54, f) == 54){
            uint32_t off = hdr[10] | (hdr[11] << 8) | (hdr[12] << 16) | ((uint32_t)hdr[13] << 24);
            int w = hdr[18] | (hdr[19] << 8), h = hdr[22] | (hdr[23] << 8), bpp = hdr[28] | (hdr[29] << 8);
            if(w == 148 && h == 148 && bpp == 24 && fseek(f, off, SEEK_SET) == 0){
                uint8_t row[148 * 3]; ok = 1;
                for(int y = 0; y < 148 && ok; y++){
                    if(fread(row, 1, sizeof row, f) != sizeof row){ ok = 0; break; }
                    uint32_t *d = px + (147 - y) * 148;
                    for(int x = 0; x < 148; x++) d[x] = 0xff000000u | (row[x * 3 + 2] << 16) | (row[x * 3 + 1] << 8) | row[x * 3];
                }
            }
        }
        fclose(f);
    }
    sd_io_end();
    if(!ok){ free(px); return NULL; }
    int v = 0; for(int i = 0; i < CC_N; i++){ if(!CC[i].px){ v = i; break; } if(CC[i].age < CC[v].age) v = i; }
    free(CC[v].px); CC[v].px = px; snprintf(CC[v].path, sizeof CC[v].path, "%s", path); CC[v].age = ++cc_clock;
    return px;
}
/* the colour of a cover from its own pixels: letterbox-trimmed, 48x48 sampled, real-colour clusters; the dominant colour,
 * or the vivid pop colour when the dominant is neutral (ui2_palette.h; the accent half is read by ui2.c via u2_cover_pal) */
static uint32_t cover_accent_px(const uint32_t *cv){ u2_pal p; u2_palette(cv, 148, 148, &p); return p.main; }
/* ---- cover thumbnails: 64x64, kept in RAM (160 of them) and on disk next to the cover as <cover>.t64 = [main colour][64*64 RGB]. A list row needs 39 px, a dial tile 89: reading
 * and sampling the 148x148 cover (65 KB off the card, 9 taps a pixel, and only 14 of them fitting in RAM) was the scroll lag. The thumbnail is 12 KB, comes back from RAM, and its main colour
 * is stored so a placeholder never has to read or analyse a cover. -------------------------------------------------------------------------------------------------------------- */
#define CT_N 160
#define CT_SZ 64
static struct { char path[300]; uint32_t *px; uint32_t main; unsigned age; } CT[CT_N]; static unsigned ct_clock;
static int thumb_file(const char *path, char *out, size_t n){ char cov[560]; if(artcache_cover_path(path, cov, sizeof cov) != 0) return 0; snprintf(out, n, "%s.t64", cov); return 1; }
static int thumb_find(const char *path){ for(int i = 0; i < CT_N; i++) if(CT[i].px && !strcmp(CT[i].path, path)){ CT[i].age = ++ct_clock; return i; } return -1; }
static int thumb_put(const char *path, const uint32_t *px, uint32_t main){
    int v = 0; for(int i = 0; i < CT_N; i++){ if(!CT[i].px){ v = i; break; } if(CT[i].age < CT[v].age) v = i; }
    if(!CT[v].px){ CT[v].px = malloc(CT_SZ * CT_SZ * 4); if(!CT[v].px) return -1; }
    memcpy(CT[v].px, px, CT_SZ * CT_SZ * 4); snprintf(CT[v].path, sizeof CT[v].path, "%s", path); CT[v].main = main; CT[v].age = ++ct_clock; return v;
}
static int thumb_load(const char *path){   /* the file -> RAM */
    char tf[600]; if(!thumb_file(path, tf, sizeof tf)) return -1;
    FILE *f = fopen(tf, "rb"); if(!f) return -1;
    uint8_t *b = malloc(4 + CT_SZ * CT_SZ * 3); uint32_t *px = malloc(CT_SZ * CT_SZ * 4); int r = -1;
    if(b && px && fread(b, 1, 4 + CT_SZ * CT_SZ * 3, f) == (size_t)(4 + CT_SZ * CT_SZ * 3)){
        for(int i = 0; i < CT_SZ * CT_SZ; i++) px[i] = 0xff000000u | (b[4 + i * 3] << 16) | (b[5 + i * 3] << 8) | b[6 + i * 3];
        r = thumb_put(path, px, (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16));
    }
    fclose(f); free(b); free(px); return r;
}
static int thumb_build(const char *path){   /* the 148 cover -> thumbnail -> file + RAM (once per song, ever) */
    const uint32_t *cv = u2dev_cover(path); if(!cv) return -1;
    uint32_t main = cover_accent_px(cv); static uint32_t px[CT_SZ * CT_SZ];
    for(int y = 0; y < CT_SZ; y++) for(int x = 0; x < CT_SZ; x++){   /* box average of the source pixels under each thumbnail pixel */
        int x0 = x * 148 / CT_SZ, x1 = (x + 1) * 148 / CT_SZ, y0 = y * 148 / CT_SZ, y1 = (y + 1) * 148 / CT_SZ; if(x1 <= x0) x1 = x0 + 1; if(y1 <= y0) y1 = y0 + 1;
        unsigned r = 0, g = 0, b = 0, n = 0; for(int yy = y0; yy < y1; yy++) for(int xx = x0; xx < x1; xx++){ uint32_t p = cv[yy * 148 + xx]; r += (p >> 16) & 255; g += (p >> 8) & 255; b += p & 255; n++; }
        px[y * CT_SZ + x] = 0xff000000u | ((r / n) << 16) | ((g / n) << 8) | (b / n);
    }
    char tf[600], tmp[620]; if(thumb_file(path, tf, sizeof tf)){
        snprintf(tmp, sizeof tmp, "%s.tmp", tf); FILE *f = fopen(tmp, "wb");
        if(f){ uint8_t h[4] = { (uint8_t)main, (uint8_t)(main >> 8), (uint8_t)(main >> 16), 0 }; int ok = fwrite(h, 1, 4, f) == 4;
            for(int i = 0; i < CT_SZ * CT_SZ && ok; i++){ uint8_t c[3] = { (uint8_t)(px[i] >> 16), (uint8_t)(px[i] >> 8), (uint8_t)px[i] }; ok = fwrite(c, 1, 3, f) == 3; }
            if(fclose(f) != 0) ok = 0; if(ok) rename(tmp, tf); else remove(tmp); }
    }
    return thumb_put(path, px, main);
}
const uint32_t *u2dev_thumb(const char *path, uint32_t *main_out, int build){
    if(!path || !path[0]) return NULL;
    int i = thumb_find(path); if(i < 0) i = thumb_load(path); if(i < 0 && build) i = thumb_build(path);
    if(i < 0) return NULL; if(main_out) *main_out = CT[i].main; return CT[i].px;
}
/* while nobody is touching the screen, make the missing thumbnails one at a time, so the lists find them ready */
static void thumb_warm(void){
    static int wi; static uint32_t lt; uint32_t nw = lv_tick_get(); if(nw - lt < 120 || lv_display_get_inactive_time(NULL) < 1500) return; lt = nw;
    while(wi < DATA.n_songs){
        char sp[300], tf[600]; int k = wi++;
        if(!mdb_song_path(sng_id[k], sp, sizeof sp) || !sp[0] || !thumb_file(sp, tf, sizeof tf) || access(tf, R_OK) == 0) continue;   /* no cover yet, or already made */
        (void)thumb_build(sp); return;   /* one per call */
    }
}
static int album_index(const char *name){ for(int i = 0; i < DATA.n_albums; i++) if(!strcmp(alb_name[i], name)) return i; return -1; }

#include "ui2_q.h"
static q_t BR; static int BR_HAVE;   /* the queue brain (ui2_q.c) and whether a song is playing / on its way. The adapter further down is the only code that talks to it. */
static int uq_idx(int id){ for(int i = 0; i < DATA.n_songs; i++) if(sng_id[i] == id) return i; return -1; }

/* ---- scores: what the person's own choices say about songs and albums (the rules live in ui2_score.c; the brain reports the events) ------------------------------ */
/* a copy of the Disc's own small data files (the score file the algorithm learns from, the battery log) on the card, next to the stats file: they survive a reflash, and are put back when the Disc has none */
#define MIRROR_DIR "/tmp/sdcard/.diskos"
static int mir_copy(const char *from, const char *to){
    FILE *a = fopen(from, "rb"); if(!a) return 0; char tmp[200]; snprintf(tmp, sizeof tmp, "%s.tmp", to); FILE *b = fopen(tmp, "wb"); if(!b){ fclose(a); return 0; }
    char buf[2048]; size_t n; int ok = 1; while((n = fread(buf, 1, sizeof buf, a)) > 0) if(fwrite(buf, 1, n, b) != n){ ok = 0; break; }
    fclose(a); if(fflush(b) != 0) ok = 0; fclose(b); if(ok) rename(tmp, to); else remove(tmp); return ok;
}
void u2_mirror_save(const char *path){ const char *nm = strrchr(path, '/'); nm = nm ? nm + 1 : path; char to[200]; if(access("/tmp/sdcard", W_OK) != 0) return; mkdir(MIRROR_DIR, 0755); snprintf(to, sizeof to, MIRROR_DIR "/%s", nm); (void)mir_copy(path, to); }
void u2_mirror_restore(const char *path){ if(access(path, F_OK) == 0) return; const char *nm = strrchr(path, '/'); nm = nm ? nm + 1 : path; char from[200]; snprintf(from, sizeof from, MIRROR_DIR "/%s", nm); if(access(from, R_OK) == 0){ (void)mir_copy(from, path); fprintf(stderr, "ui2: %s restored from the card\n", nm); } }
#define SCFILE "/usr/data/ui2_scores.txt"
static sc_t SC; static int SC_LOADED, SC_TRIES; static uint32_t SC_NEXT, SC_DIRTY_T; static unsigned SC_SAVED_GEN, SC_SEEN_GEN, SC_APPLIED_GEN = ~0u;
static uint32_t alb_key(int ai){ return ai >= 0 && ai < DATA.n_albums && DATA.albums[ai].name ? sc_hash(DATA.albums[ai].name) : 0; }
static void br_score(void *u, int e, int id){ (void)u; if(id > 0) sc_add(&SC, SC_SONG, (uint32_t)id, e == SE_PLAY); }
static void sc_album_play(int ai){ uint32_t k = alb_key(ai); if(k) sc_add(&SC, SC_ALBUM, k, 1); }
static int sc_load(void){   /* 1 = done (or nothing to load), 0 = the library was busy: try again */
    u2_mirror_restore(SCFILE); FILE *f = fopen(SCFILE, "r"); if(!f) return 1;
    sc_t *t = malloc(sizeof *t); if(!t){ fclose(f); return 1; } sc_init(t);
    char ln[420]; int busy = 0;
    while(fgets(ln, sizeof ln, f)){
        size_t L = strlen(ln); while(L && (ln[L - 1] == '\n' || ln[L - 1] == '\r')) ln[--L] = 0;
        char kind = ln[0]; unsigned up, dn; int off = 0; if(L < 6 || ln[1] != '\t' || sscanf(ln + 2, "%u\t%u\t%n", &up, &dn, &off) < 2 || off <= 0) continue;
        const char *rest = ln + 2 + off;
        if(kind == 'S'){ int id = mdb_song_id_by_path(rest); if(id < 0){ busy = 1; break; } if(id > 0) sc_set(t, SC_SONG, (uint32_t)id, (int)up, (int)dn); }
        else if(kind == 'A') sc_set(t, SC_ALBUM, (uint32_t)strtoul(rest, NULL, 16), (int)up, (int)dn);
    }
    fclose(f);
    if(!busy) for(int kd = 0; kd < SC_KINDS; kd++) for(int i = 0; i < t->n[kd]; i++){ int eu = 0, ed = 0; sc_counts(&SC, kd, t->r[kd][i].k, &eu, &ed); sc_set(&SC, kd, t->r[kd][i].k, eu + t->r[kd][i].up, ed + t->r[kd][i].dn); }
    free(t); return !busy;
}
static void sc_save(void){
    FILE *f = fopen(SCFILE ".tmp", "w"); if(!f) return; int ok = 1;
    for(int i = 0; i < SC.n[SC_SONG]; i++){ char sp[300]; const sc_rec *r = &SC.r[SC_SONG][i]; if(mdb_song_path((int)r->k, sp, sizeof sp) == 1 && sp[0] && !strchr(sp, '\n')) fprintf(f, "S\t%u\t%u\t%s\n", r->up, r->dn, sp); }
    for(int i = 0; i < SC.n[SC_ALBUM]; i++){ const sc_rec *r = &SC.r[SC_ALBUM][i]; fprintf(f, "A\t%u\t%u\t%08x\n", r->up, r->dn, (unsigned)r->k); }
    if(fflush(f) != 0) ok = 0; fclose(f);
    if(ok){ rename(SCFILE ".tmp", SCFILE); u2_mirror_save(SCFILE); } else remove(SCFILE ".tmp");
}
static void sc_apply(void){   /* the songs' plays (deliberate taps) and score, for the artist page, the dial and Auto Play */
    for(int k = 0; k < DATA.n_songs && k < HUB_SNG; k++){ int up = 0, dn = 0; sc_counts(&SC, SC_SONG, (uint32_t)sng_id[k], &up, &dn); SNG[k].plays = up; SNG[k].score = sc_score(&SC, SC_SONG, (uint32_t)sng_id[k]); }
    SC_APPLIED_GEN = SC.gen;
}
static void sc_poll(void){
    uint32_t now = lv_tick_get();
    if(!SC_LOADED && (int32_t)(now - SC_NEXT) >= 0){ if(sc_load() || ++SC_TRIES >= 10) SC_LOADED = 1; else SC_NEXT = now + 1000; if(SC_LOADED) SC_SAVED_GEN = SC.gen; }
    if(SC.gen != SC_SEEN_GEN){ SC_SEEN_GEN = SC.gen; SC_DIRTY_T = now; }
    if(SC_LOADED && SC.gen != SC_SAVED_GEN && now - SC_DIRTY_T > 8000){ sc_save(); SC_SAVED_GEN = SC.gen; }   /* written once the person has been quiet for 8 s */
    static uint32_t la; if(SC.gen != SC_APPLIED_GEN && now - la > 1000){ la = now; sc_apply(); }
}
static uint32_t name_rgb(const char *s); static void mkg(char *out, uint32_t c, const char *path);
/* the row a queued song draws from: its library slot, else a queue-only slot read straight from the library. Always answers, so the screen has one row per brain row. */
static int vs_idx(int id){
    int i = uq_idx(id); if(i >= 0) return i;
    int j = -1; for(int z = 0; z < OVN; z++) if(ov_id[z] == id){ j = z; break; }
    if(j >= 0 && ov_ok[j]) return OVB + j;
    if(j < 0){ j = ov_next; ov_next = (ov_next + 1) % OVN; ov_id[j] = id; ov_ok[j] = 0; }
    mdb_srow_t r; memset(&r, 0, sizeof r);
    if(mdb_song_rows(&id, 1, &r, NULL) == 1){
        snprintf(ov_t[j], MDB_STR, "%s", r.title); snprintf(ov_a[j], MDB_STR, "%s", r.artist); snprintf(ov_al[j], MDB_STR, "%s", r.album);
        int rgb = r.path[0] ? mdb_song_accent(r.path) : 0; mkg(ov_g[j], rgb > 0 ? (uint32_t)rgb : name_rgb(r.title), r.path);
        SNG[OVB + j] = (u2_song){ ov_t[j], ov_a[j], ov_al[j], r.dur_ms / 1000, ov_g[j], 0, -1 }; ov_ok[j] = 1;
    } else if(!SNG[OVB + j].title){ snprintf(ov_t[j], MDB_STR, "Song"); ov_a[j][0] = 0; ov_al[j][0] = 0; mkg(ov_g[j], 0x444444, NULL); SNG[OVB + j] = (u2_song){ ov_t[j], ov_a[j], ov_al[j], 0, ov_g[j], 0, -1 }; }
    return OVB + j;
}
static int path_id(const char *path){   /* the song id of a path (cached: asked several times a second) */
    static char cp[256]; static int ci;
    if(!path || !path[0]) return 0;
    if(ci > 0 && !strcmp(cp, path)) return ci;
    int id = mdb_song_id_by_path(path);
    if(id > 0){ snprintf(cp, sizeof cp, "%s", path); ci = id; return id; }
    return 0;
}
static int pend_play = -1; static uint32_t pend_pt;
static uint32_t g_play_sent_t; static int g_play_sent_ho;   /* when the queue last asked the player for a song, and whether it was a hand-over: the gap log below ties silence to it */
static uint32_t hold_play_until;   /* a seek or a song change makes the player blink through paused: the play icon stays on for this long */
/* the stats file on the SSD: one line per song played (TSV, appended): epoch, event (end = played to the end, skip = left early), title, artist, album, seconds heard, song length.
 * The next song's row follows, so "what played after what" and "what was skipped after what" read straight off the file. Created when missing; a missing card is silently ignored. */
static void stats_poll(void){
    static int cur = -2; static char t[160], ar[160], al[160]; static int pos, dur, started; static time_t t0;
    int now = DATA.now; const u2_song *sg = (now >= 0 && now < DATA.n_songs + 1) ? &DATA.songs[now] : NULL;
    int id = sg ? (int)(((size_t)(sg->title ? sg->title[0] : 0) << 8) ^ (size_t)(sg->title ? strlen(sg->title) : 0) ^ ((size_t)(sg->artist ? strlen(sg->artist) : 0) << 16)) : -1;
    if(started && sg && id == cur){ if(DATA.pos_s > pos) pos = DATA.pos_s; return; }
    if(started){ FILE *f = fopen("/tmp/sdcard/.diskos/ui2_stats.tsv", "a"); if(!f){ mkdir("/tmp/sdcard/.diskos", 0755); f = fopen("/tmp/sdcard/.diskos/ui2_stats.tsv", "a"); }
        if(f){ fprintf(f, "%ld\t%s\t%s\t%s\t%s\t%d\t%d\n", (long)t0, dur > 0 && pos >= dur - 3 ? "end" : "skip", t, ar, al, pos, dur); fclose(f); } started = 0; }
    cur = id; if(sg){ snprintf(t, sizeof t, "%s", sg->title ? sg->title : ""); snprintf(ar, sizeof ar, "%s", sg->artist ? sg->artist : ""); snprintf(al, sizeof al, "%s", sg->album ? sg->album : "");
        for(char *p = t; *p; p++) if(*p == '\t' || *p == '\n') *p = ' ';
        for(char *p = ar; *p; p++) if(*p == '\t' || *p == '\n') *p = ' ';
        for(char *p = al; *p; p++) if(*p == '\t' || *p == '\n') *p = ' ';
        pos = DATA.pos_s; dur = sg->dur_s; t0 = time(NULL); started = DATA.playing || pos > 0; }
}
/* "Radios only on their page": Wi-Fi and Bluetooth go off after half a minute away from their own page (Wi-Fi: also never while casting; Bluetooth: never while a device is connected),
 * and come back on when their page is opened. Only a radio this switch turned off is ever turned back on. */
#include "playback.h"
static int bt_has_link(void){ DIR *d = opendir("/sys/class/bluetooth"); if(!d) return 0; struct dirent *e; int n = 0; while((e = readdir(d))) if(!strncmp(e->d_name, "hci0:", 5)) n++; closedir(d); return n > 0; }
static void radios_poll(void){
    static int off_wifi, off_bt; static uint32_t away; int on = cfg_get_int("ui2_radios_page", 0) != 0; int scr = screen_current();
    int on_w = scr == SCR_WIFI || scr == SCR_WIFI_INFO, on_b = scr == SCR_BT || scr == SCR_BT_INFO;
    if(!on || on_w || on_b || !away){ if(on_w || on_b || !on) away = 0; if(!away && on && !on_w && !on_b) away = lv_tick_get() | 1; }
    if(!on || on_w){ if(off_wifi){ off_wifi = 0; wifi_power_set(1); } }
    if(!on || on_b){ if(off_bt){ off_bt = 0; bt_power_set(1); } }
    if(!on || !away || lv_tick_elaps(away) < 30000) return;
    if(!off_wifi && wifi_control_on() && playback_source() != PB_SRC_CAST && !wifi_power_pending()){ off_wifi = 1; wifi_power_set(0); fprintf(stderr, "u2radios: wifi off (away from its page)\n"); }
    if(!off_bt && bt_control_on() && !bt_has_link() && !bt_power_pending()){ off_bt = 1; bt_power_set(0); fprintf(stderr, "u2radios: bluetooth off (away from its page)\n"); }
}
void u2dev_batt_poll(void){   /* the battery and the charger are read every 2 s on their own, so the island follows them between screen changes */
    static uint32_t last; static int have; if(have && lv_tick_elaps(last) < 2000) return; have = 1; last = lv_tick_get();
    DATA.batt = batt_pct(); { long cur = 0; int rep = 0; DATA.charging = power_charging(&cur, &rep) > 0; }
    stats_poll(); radios_poll();
    {   /* battery saver caps the CPU one step below its top speed (when the kernel offers frequency steps); the cap is lifted again when it ends */
        static int was = -1; int now = u2_saver() ? 1 : 0;
        if(now != was){ was = now; FILE *f = fopen("/sys/devices/system/cpu/cpu0/cpufreq/scaling_available_frequencies", "r");
            if(f){ long fr[16]; int n = 0; while(n < 16 && fscanf(f, "%ld", &fr[n]) == 1) n++; fclose(f);
                if(n >= 2){ long lo = fr[0], hi = fr[0], mid = 0; for(int i = 1; i < n; i++){ if(fr[i] < lo) lo = fr[i]; if(fr[i] > hi) hi = fr[i]; }
                    for(int i = 0; i < n; i++) if(fr[i] < hi && fr[i] > mid) mid = fr[i];
                    f = fopen("/sys/devices/system/cpu/cpu0/cpufreq/scaling_max_freq", "w"); if(f){ fprintf(f, "%ld", now ? mid : hi); fclose(f); } } } }
    }
}
static void light_refresh(void){
    time_t t = time(NULL); struct tm tm; localtime_r(&t, &tm);
    DATA.hour = tm.tm_hour; DATA.min = tm.tm_min; DATA.batt = batt_pct(); { long cur = 0; int rep = 0; DATA.charging = power_charging(&cur, &rep) > 0; }
    track_state_t st; ipc_get_state(&st);
    DATA.playing = ui_view_playing();
    int hold_play = pend_play == 1 || (hold_play_until && (int32_t)(lv_tick_get() - hold_play_until) < 0);
    if(pend_play >= 0){ if(DATA.playing == pend_play || lv_tick_get() - pend_pt > 3000) pend_play = -1; else DATA.playing = pend_play; }
    if(DATA.playing && !hold_play && ui_local_pcm_paused()) DATA.playing = 0;
    if(hold_play_until){ if((int32_t)(lv_tick_get() - hold_play_until) < 0) DATA.playing = 1; else hold_play_until = 0; }   /* the output itself says paused: no waiting ~1.6 s for the position to stall (not while a tap's play is still starting) */   /* a tapped play/pause stands until the player agrees (or 3 s pass) */
    { static int lq = -1; if(DATA.playing != lq){ lq = DATA.playing; fprintf(stderr, "pausedbg: ui playing=%d t=%u src=%d scr=%d pcm_paused=%d hold=%d\n", DATA.playing, lv_tick_get(), ui_get_source_mode(), screen_current(), ui_local_pcm_paused(), hold_play_until != 0); fflush(stderr); } }   /* src 1 = USB DAC: a dropout after leaving Now Playing shows its screen and the output state here */
    int pend_idx = BR.sent_id > 0 ? uq_idx(BR.sent_id) : -1;   /* a song the queue has just asked for shows as playing at once; the player catches up a moment later */
    if(pend_idx >= 0 && pend_idx < DATA.n_songs){
        static int seen = -2; u2_song *s = &SNG[DATA.n_songs]; *s = SNG[pend_idx]; DATA.now = DATA.n_songs; DATA.pos_s = 0;
        if(seen != pend_idx){ seen = pend_idx; DATA.now_ser++; }
        return;
    }
    if(st.have_track && st.path[0]){
        const char *ti = ipc_display_title(&st);
        snprintf(now_title, sizeof now_title, "%s", ti && ti[0] ? ti : "Untitled");
        snprintf(now_artist, sizeof now_artist, "%s", st.artist);
        now_album[0] = 0; char ar[MDB_STR];
        mdb_song_meta_by_path(st.path, now_album, sizeof now_album, ar, sizeof ar);
        u2_song *s = &SNG[DATA.n_songs];
        s->title = now_title; s->artist = now_artist; s->album = now_album[0] ? now_album : now_title;
        s->dur_s = (int)(st.duration_ms / 1000); s->plays = 0;
        static char last_path[256]; static uint32_t last_rgb; static int from_cov;
        if(strcmp(last_path, st.path)){ DATA.now_ser++; snprintf(last_path, sizeof last_path, "%s", st.path); from_cov = 0; int r = mdb_song_accent(st.path); last_rgb = r > 0 ? (uint32_t)r : name_rgb(now_title); mkg(now_g, last_rgb, st.path); }
        if(!from_cov){   /* the cover's own colour, as soon as its picture is on the card (the player's stored accent is only a stand-in) */
            static uint32_t cvt; if(lv_tick_get() - cvt > 700){ cvt = lv_tick_get(); const uint32_t *cv = u2dev_cover(st.path);
                if(cv){ from_cov = 1; last_rgb = cover_accent_px(cv); mkg(now_g, last_rgb, st.path); DATA.now_col_ser++; } } }
        s->g = now_g; s->ai = album_index(s->album);
        DATA.now = DATA.n_songs; { long pm; unsigned rx; long ex = st.position_ms; if(ipc_get_position(&pm, &rx)){ ex = pm; if(ui_view_playing()){ int32_t el = (int32_t)(lv_tick_get() - rx); if(el < 0) el = 0; if(el > 1500) el = 1500; ex += el; } } DATA.pos_s = (int)(ex / 1000); }
    } else DATA.now = -1;
}

static void rebuild(int scr){ lv_obj_t *r = screen_get_root(scr); if(r) lv_obj_clean(r); }
static int u32_cmp(const void *x, const void *y){ uint32_t a = *(const uint32_t *)x, b = *(const uint32_t *)y; return a < b ? -1 : a > b; }
static void full_refresh(void){
    /* The albums / artists / songs tables below take seconds on a big library (every artist is matched against every song, every song's cover is looked up on the card).
     * They only change when the catalogue does, so they are rebuilt then; entering Home / the hub again only redoes the cheap part (the play-count dial). */
    static unsigned s_ser = ~0u; static int s_n, s_m, s_k; unsigned ser = mdb_serial(); int n, m, k; uint32_t t_fr = lv_tick_get();
    int s_cached = 0; if(ser == s_ser && DATA.n_songs > 0){ s_cached = 1; n = s_n; m = s_m; k = s_k; goto dial; }
    n = mdb_album_count(); if(n > HUB_ALB) n = HUB_ALB;
    n = n > 0 ? mdb_albums(alb_name, alb_art, alb_cnt, n) : 0; if(n > HUB_ALB) n = HUB_ALB;
    int reps[HUB_ALB]; memset(reps, 0, sizeof reps);
    int rn = n > 0 ? mdb_album_rep_ids(reps, HUB_ALB) : 0; (void)rn;
    for(int i = 0; i < n; i++){
        char cp[256]; uint32_t c = acc_for_id(reps[i], alb_name[i], cp, sizeof cp); mkg(alb_g[i], c, cp);
        ALB[i] = (u2_album){ alb_name[i], alb_art[i], alb_g[i], 0, alb_cnt[i], "", 0 };
    }
    memset(alb_dur, 0, sizeof alb_dur);
    for(int i = 0, tot = mdb_song_count(); i < tot && n > 0; i++){ const mdb_song_t *s = mdb_song(i); if(!s || !s->album[0]) continue; for(int j = 0; j < n; j++) if(!strcmp(alb_name[j], s->album)){ alb_dur[j] += s->dur_ms / 1000; break; } }
    for(int i = 0; i < n; i++) ALB[i].dur_s = alb_dur[i];
    DATA.albums = ALB; DATA.n_albums = n;
    m = mdb_artist_count(); if(m > HUB_ART) m = HUB_ART;
    m = m > 0 ? mdb_artists(art_name, m) : 0; if(m > HUB_ART) m = HUB_ART;
    for(int i = 0; i < m; i++){
        { char sp[300] = ""; art_lpic[i][0] = art_lban[i][0] = 0;   /* their own artist.jpg / banner.jpg, if the folder has them */
          for(int t = 0, tot = mdb_song_count(); t < tot; t++){ const mdb_song_t *sg = mdb_song(t); if(sg && !strcmp(sg->artist, art_name[i]) && mdb_song_path(sg->id, sp, sizeof sp) == 1){ ap_local_find(i, sp); break; } } }
        art_gp[i] = NULL; for(int j = 0; j < n; j++) if(!strcmp(alb_art[j], art_name[i])){ art_gp[i] = alb_g[j]; break; }
        
        { char pp[300]; if(ap_pic_path(i, pp, sizeof pp)){ mkg(art_gb[i], name_rgb(art_name[i]), pp); art_gp[i] = art_gb[i]; art_pic[i] = 2; } }
           /* a fetched artist picture wins over the first album's cover */
        if(!art_gp[i]){ mkg(art_gb[i], name_rgb(art_name[i]), NULL); art_gp[i] = art_gb[i]; }
        ART[i] = (u2_artist){ art_name[i], 0, 0, art_gp[i], art_lban[i][0] ? art_lban[i] : NULL };
    }
    DATA.artists = ART; DATA.n_artists = m;
    /* songs[]: the library in album order, so an album page can list its tracks; most-played ones get tiles on the dial */
    k = 0; int total = mdb_song_count();
    for(int i = 0; i < total && k < HUB_SNG; i++){
        const mdb_song_t *s = mdb_song(i); if(!s) continue;
        snprintf(sng_t[k], MDB_STR, "%s", s->title); snprintf(sng_a[k], MDB_STR, "%s", s->artist); snprintf(sng_al[k], MDB_STR, "%s", s->album);
        sng_id[k] = s->id;
        int ai = album_index(sng_al[k]);
        const char *g = ai >= 0 ? alb_g[ai] : alb_g[HUB_ALB];
        if(ai < 0) mkg(alb_g[HUB_ALB], name_rgb(sng_t[k]), NULL);
        {   /* the song's OWN cover when the cache has one (an album's songs need not share a picture); otherwise the album's */
            char sp[300], cv[600]; const char *ag = ai >= 0 ? alb_g[ai] : NULL, *sep = ag ? strchr(ag, 1) : NULL;
            if(ag && mdb_song_path(s->id, sp, sizeof sp) && sp[0] && artcache_cover_path(sp, cv, sizeof cv) == 0){
                snprintf(sng_g[k], sizeof sng_g[k], "%.*s\x01%s", (int)(sep ? sep - ag : (long)strlen(ag)), ag, sp); g = sng_g[k];
            }
        }
        SNG[k] = (u2_song){ sng_t[k], sng_a[k], sng_al[k], s->dur_ms / 1000, g, 0, ai };
        k++;
    }
    DATA.songs = SNG; DATA.n_songs = k; DATA.ov_from = OVB; DATA.ov_n = OVN;
    {   /* per-artist counts from the SAME credit matching the artist's own song list uses (mdb_artist_songs): a song counts for
         * every artist credited on it ("A; B" -> A and B), and an album counts for every artist with a song on it - not only for
         * the one name the album cache keeps as its artist (that left split credits and guest artists at 0 songs / 0 albums) */
        int tot = mdb_song_count();
        const mdb_song_t **hit = tot > 0 ? malloc((size_t)tot * sizeof *hit) : NULL;
        uint32_t *ah = tot > 0 ? malloc((size_t)tot * sizeof *ah) : NULL;
        for(int i = 0; i < m; i++){
            int ns = hit ? mdb_artist_songs(art_name[i], hit, tot) : 0, na = 0;
            if(ah && ns > 0){
                int c = 0;
                for(int j = 0; j < ns; j++) if(hit[j]->album[0]) ah[c++] = (uint32_t)hit[j]->album_h;
                qsort(ah, (size_t)c, sizeof *ah, u32_cmp);
                for(int a = 0; a < c; a++) if(a == 0 || ah[a] != ah[a-1]) na++;
            }
            ART[i].n_albums = na; ART[i].n_songs = ns;
        }
        free(hit); free(ah);
    }
    for(int i = 0; i < n; i++) ALB[i].n_songs = alb_cnt[i];
    s_ser = ser; s_n = n; s_m = m; s_k = k;
    dial: ;
    /* dial: eighteen tiles (three pages) of what is played most - songs by PLAY_STATS, topped up with the most recent - with an album tile after every fourth song */
    int nd = 0;
    {
        enum { DS = 14, DA = 4 };
        int pick[DS], np = 0, apick[DA], na = 0;
        mdb_song_t *tmp = malloc(40 * sizeof *tmp);
        sc_apply();
        for(int z = 0; z < DS; z++){ int b = -1; float bs = 0; for(int j = 0; j < k; j++){ int dup = 0; for(int y = 0; y < np; y++) if(pick[y] == j) dup = 1; if(!dup && SNG[j].score > bs){ bs = SNG[j].score; b = j; } } if(b < 0) break; pick[np++] = b; }   /* what the person picks most goes first */
        for(int pass = 0; pass < 2 && tmp; pass++){
            int c = pass == 0 ? mdb_mostplayed(tmp, 40) : mdb_recent(tmp, 40);
            for(int q = 0; q < c && np < DS; q++){
                int j = -1; for(int z = 0; z < k; z++) if(sng_id[z] == tmp[q].id){ j = z; break; }
                if(j < 0) continue; int dup = 0; for(int z = 0; z < np; z++) if(pick[z] == j) dup = 1;
                if(!dup) pick[np++] = j;
            }
        }
        free(tmp);
        for(int j = 0; j < k && np < DS; j++){ int dup = 0; for(int z = 0; z < np; z++) if(pick[z] == j) dup = 1; if(!dup) pick[np++] = j; }
        for(int z = 0; z < DA && na < DA; z++){ int b = -1; float bs = 0; for(int ai = 0; ai < n; ai++){ int dup = 0; for(int y = 0; y < na; y++) if(apick[y] == ai) dup = 1; float sc = sc_score(&SC, SC_ALBUM, alb_key(ai)); if(!dup && sc > bs){ bs = sc; b = ai; } } if(b < 0) break; apick[na++] = b; }
        for(int z = 0; z < np && na < DA; z++){ int ai = SNG[pick[z]].ai, dup = ai < 0; for(int y = 0; y < na; y++) if(apick[y] == ai) dup = 1; if(!dup) apick[na++] = ai; }
        for(int ai = 0; ai < n && na < DA; ai++){ int dup = 0; for(int y = 0; y < na; y++) if(apick[y] == ai) dup = 1; if(!dup) apick[na++] = ai; }
        int an = 0;
        for(int j = 0; j < np; j++){ DIAL[nd++] = (u2_dial){ 0, pick[j] }; if(j % 4 == 3 && an < na) DIAL[nd++] = (u2_dial){ 1, apick[an++] }; }
        while(an < na) DIAL[nd++] = (u2_dial){ 1, apick[an++] };
    }
    DATA.dial = DIAL; DATA.n_dial = nd;
    int gn = mdb_genre_count(); if(gn > HUB_GEN) gn = HUB_GEN;
    gn = gn > 0 ? mdb_genres(gen_name, gen_cnt, gn) : 0; if(gn > HUB_GEN) gn = HUB_GEN;
    for(int i = 0; i < gn; i++) gen_p[i] = gen_name[i];
    DATA.genres = gen_p; DATA.genre_counts = gen_cnt; DATA.n_genres = gn;
    light_refresh();
    fprintf(stderr, "u2time full_refresh %u ms (%s)\n", (unsigned)(lv_tick_get() - t_fr), s_cached ? "cached" : "rebuilt"); fflush(stderr);
}

/* ---- actions ---------------------------------------------------------------------------------------------------- */
static void a_menu(int i){
    static const int scr[7] = { SCR_U2HUB, SCR_U2HUB, SCR_NOWPLAYING, SCR_U2USB, SCR_U2THEMES, SCR_SEARCH, SCR_U2SET };
    if(i == -1){ screen_show(SCR_HOME); return; }   /* the menu itself (the wheel) */
    if(i < 0 || i > 6) return;
    if(i == 0){ u2_hub_reset(); u2_hub_set_tab(u2_hub_songs() ? 0 : u2_hub_tab()); }   /* Music keeps the Albums / Artists / Genres tab you left, never the Songs page */
    else if(i == 1) u2_hub_set_tab(3);                                                /* Home: the speed dial page, its own entry in the menu */
    screen_show(scr[i]);
}
/* genres: the songs of genre g, as indices into DATA.songs (matched by song id; the dial only holds what fit) */
static int a_genre_songs(int g, int *out, int cap){
    if(g < 0 || g >= DATA.n_genres) return 0;
    static const mdb_song_t *gs[HUB_SNG]; int n = mdb_genre_songs(gen_name[g], gs, HUB_SNG), k = 0;
    for(int i = 0; i < n && k < cap; i++) for(int j = 0; j < DATA.n_songs; j++) if(sng_id[j] == gs[i]->id){ out[k++] = j; break; }
    return k;
}
static void a_open_genre(int i){ u2dev_open_genre(i); }
static int a_usb_state(void){ return ui_get_source_mode() == 1; }
static void a_usb_toggle(void){   /* anything that is not Local (USB DAC, storage, unknown -1 after a failed switch) goes back to Local; only Local goes to USB DAC */
    int m = ui_get_source_mode(), to = (m == 0) ? 1 : 0;
    fprintf(stderr, "u2usb toggle: source_mode=%d -> %d\n", m, to); fflush(stderr);
    tx_route(&TX, to, lv_tick_get()); u2dev_refresh(SCR_U2USB);
}
static void a_usb_modes(void){ modes_open(); }
static void a_album(int i){ u2dev_open_album(i); }
static void a_artist(int i){ u2dev_open_artist(i); }
/* ====================================================================================================================
 * THE QUEUE. ui2_q.c owns it: one list, one cursor, the protective window around every song change. This file is only the
 * adapter. A screen's request becomes a command (br_cmd); the player's state goes into the brain on every tick (br_pump); what
 * the brain decides (start this song, warm that one) is carried out by the br_* callbacks. Nothing below writes the list. */
extern int u2_scrubbing(void);
static int q_has_id(int id){ for(int i = 0; i < BR.n; i++) if(BR.it[i].id == id) return 1; return 0; }
#define UAMAX 15
static int AP_ON = 1, AP_MODE, AP_LOADED, AU[64], AUN, PL[400], PLN;   /* AP_MODE: 0 auto, 1 random, 2 artist; PL: songs played this session; AU: songs Auto Play suggested */
static void ap_note(int id); static void ap_fill(int toast); static void ap_load(void);
/* ---- THE TRANSPORT --------------------------------------------------------------------------------------------------------------
 * Nothing in this file talks to the player. The brain (ui2_q.c) decides WHICH song; the transport (ui2_tx.c, bound to the firmware in
 * ui2_tx_hw.c) is the one writer: it sends nothing while the player is in the middle of a change, keeps only the newest request meanwhile,
 * and redoes the output set-up when a change turns out silent. ui2_nowrite.h poisons every direct call, so a new code path cannot bypass it.
 *
 * THE QUEUE WINDOW. When the queue starts a song, the player is handed that song and the next ones (the queue's own rows, then Auto Play's
 * suggestions) as its list, in our order, with its output in Sequential. It then moves from song to song by itself, with nothing sent from
 * here in the middle of a change; the queue only watches that the song it lands on is the one expected. When the window runs out, or the queue
 * is edited so the player's next song is no longer ours, the queue plays its own song the normal way (one gap, never the wrong song). The queue
 * does the shuffling and repeating (Play Mode is mirrored into it). Play Mode Repeat One / Single stay with the player: no window. */
#define WIN_MAX 12
static int br_win(void *u, int id, int *ids, int cap){
    (void)u; int wm = cfg_get_int("work_mode", 0);
    if(wm == 2 || wm == 4) return 0;
    int at = -1;
    if(BR.cur >= 0 && BR.cur < BR.n && BR.it[BR.cur].id == id) at = BR.cur;
    else for(int i = 0; i < BR.n && at < 0; i++) if(BR.it[i].id == id) at = i;
    if(at < 0) return 0;
    if(cap > WIN_MAX) cap = WIN_MAX;
    int n = 0;
    for(int i = at; i < BR.n && n < cap; i++) ids[n++] = BR.it[i].id;
    if(BR.autoplay && BR.repeat == QR_OFF) for(int i = 0; i < BR.sgn && n < cap; i++) ids[n++] = BR.sg[i];
    return n;
}
static void br_sent(void){   /* the screen's bookkeeping after the transport actually sent a play (now, or when it released a held one) */
    static unsigned seen; if(TX.n_play == seen) return; seen = TX.n_play;
    g_play_sent_t = lv_tick_get(); g_play_sent_ho = TX.last_ho;
    if(DATA.playing){ pend_play = 1; pend_pt = lv_tick_get(); hold_play_until = lv_tick_get() + 1500; }   /* the play icon stays on while the player blinks through paused to load the next song */
}
static void br_play(void *u, int id, int handover){ (void)u; tx_play(&TX, id, handover, lv_tick_get()); br_sent(); }
static void br_prep(void *u, int id){ (void)u; char sp[300]; if(mdb_song_path(id, sp, sizeof sp) && sp[0]) (void)u2dev_cover(sp); }   /* the next song's cover and colours are ready before it starts */
static void br_stop(void *u){ (void)u; fprintf(stderr, "u2queue end: nothing left to play\n"); fflush(stderr);
    if(ui_view_playing()) tx_pause(&TX, 1, lv_tick_get()); }   /* Auto Play off and the last song over: it waits where it ended (paused) instead of carrying on through the player's own order */
extern unsigned ui_user_play_seq(void); extern void u2_toast_pub(const char *msg);
static void br_park(void *u){ (void)u; tx_park(&TX, ui_view_playing(), lv_tick_get()); }   /* the player went on by itself with Auto Play off: pause it, do not queue it */
static void br_fw(void *u, int dir){ (void)u; tx_fw(&TX, dir, lv_tick_get()); }   /* the queue has nothing to say: the player's own next / previous */
static const q_out BR_OUT = { NULL, br_play, br_prep, br_stop, br_fw, br_park, br_score };
static const char *song_path_cached(int id){ static int cid; static char cp[300]; if(id <= 0) return ""; if(id != cid){ cp[0] = 0; if(!mdb_song_path(id, cp, sizeof cp)) cp[0] = 0; cid = id; } return cp; }
static void br_player(q_player *p){
    static q_player lp; static uint32_t lpt;
    track_state_t st; ipc_get_state(&st);
    memset(p, 0, sizeof *p);
    p->have = st.have_track && st.path[0]; p->id = p->have ? path_id(st.path) : 0;
    p->playing = ui_view_playing() && !ui_local_pcm_paused(); p->scrubbing = u2_scrubbing(); p->busy = ui_play_pending();
    p->pos_ms = (long)st.position_ms; p->dur_ms = (long)st.duration_ms;
    { int want = BR.sent_id > 0 ? BR.sent_id : (BR.cur >= 0 && BR.cur < BR.n ? BR.it[BR.cur].id : 0);   /* the same file under another library id (a duplicate row) is still the song the queue asked for: never a reason to play it again */
      if(p->have && want > 0 && p->id != want && !strcmp(song_path_cached(want), st.path)) p->id = want; }
    { static unsigned seen_seq; unsigned sq = ui_user_play_seq(); int insync = p->have && BR.cur >= 0 && BR.cur < BR.n && p->id == BR.it[BR.cur].id;
      if(insync || BR.sent_id > 0) seen_seq = sq; p->self = p->have && !insync && sq == seen_seq; }   /* no one has asked the player for a song since the queue last agreed with it */
    if(p->have){ lp = *p; lpt = lv_tick_get(); }
    else if(lp.have && ui_local_pcm_running() && lv_tick_get() - lpt < 2500){ *p = lp; p->pos_ms = p->dur_ms; }   /* the player has reported the end but its output is still playing out the last of the song: the song has not ended yet */
}
static long g_sk_tgt = -1; static uint32_t g_sk_t;   /* the last seek's target and time: the log says where it really landed */

/* ---- the queue survives a restart: paths, the cursor, repeat and shuffle, in one small file written after each change settles ---------------------------------- */
#define QFILE "/usr/data/ui2_queue.txt"
static int qs_restored, qs_tries, qs_dirty; static uint32_t qs_t0, qs_dirty_t, qs_next_try, qs_hash_last; static unsigned qs_gen_seen = ~0u;
#define QPC 320
static struct { int id; char p[256]; } qpc[QPC]; static int qpc_next;
static const char *qpath(int id){   /* a song's path, remembered: the file is written from the brain's rows and must not ask the database 256 times */
    for(int i = 0; i < QPC; i++) if(qpc[i].id == id) return qpc[i].p;
    char t[256]; int r = mdb_song_path(id, t, sizeof t); if(r != 1 || !t[0]) return NULL;
    int j = qpc_next; qpc_next = (qpc_next + 1) % QPC; qpc[j].id = id; snprintf(qpc[j].p, sizeof qpc[j].p, "%s", t); return qpc[j].p;
}
static uint32_t qs_hash(void){ uint32_t h = 2166136261u; for(int i = 0; i < BR.n; i++){ h = (h ^ (uint32_t)BR.it[i].id) * 16777619u; } h = (h ^ (uint32_t)(BR.cur + 2)) * 16777619u; h = (h ^ (uint32_t)(BR.repeat * 4 + BR.shuffle + 1)) * 16777619u; return h; }
static int qs_save(void){
    if(BR.n <= 0){ qs_hash_last = qs_hash(); return 1; }   /* nothing queued: keep what was saved */
    uint32_t h = qs_hash(); if(h == qs_hash_last) return 1;
    const char *pa[Q_MAX]; for(int i = 0; i < BR.n; i++){ pa[i] = qpath(BR.it[i].id); if(!pa[i]) return 0; }   /* the database was busy: try again shortly */
    FILE *f = fopen(QFILE ".tmp", "w"); if(!f) return 0;
    fprintf(f, "ui2q 1\n%d %d %d\n", BR.cur, BR.repeat, BR.shuffle);
    for(int i = 0; i < BR.n; i++) fprintf(f, "%s\n", pa[i]);
    int ok = fflush(f) == 0; fclose(f);
    if(ok && rename(QFILE ".tmp", QFILE) == 0){ qs_hash_last = h; fprintf(stderr, "u2queue saved n=%d cur=%d\n", BR.n, BR.cur); fflush(stderr); return 1; }
    return 0;
}
static void qs_restore(void){
    FILE *f = fopen(QFILE, "r"); if(!f){ qs_restored = 1; return; }
    char ln[300]; int cur = -1, rep = 0, shf = 0, ids[Q_MAX], n = 0, newcur = -1, idx = 0, busy = 0;
    if(!fgets(ln, sizeof ln, f) || strncmp(ln, "ui2q 1", 6) || !fgets(ln, sizeof ln, f) || sscanf(ln, "%d %d %d", &cur, &rep, &shf) < 1){ fclose(f); qs_restored = 1; return; }
    while(n < Q_MAX && fgets(ln, sizeof ln, f)){
        size_t L = strlen(ln); while(L && (ln[L - 1] == '\n' || ln[L - 1] == '\r')) ln[--L] = 0; if(!L) continue;
        int id = mdb_song_id_by_path(ln);
        if(id < 0){ busy = 1; break; }
        if(idx == cur) newcur = n;   /* the cursor follows its song even when songs before it are gone from the library */
        idx++;
        if(id > 0) ids[n++] = id;
    }
    fclose(f);
    if(busy){ if(++qs_tries < 10){ qs_next_try = lv_tick_get() + 1000; return; } qs_restored = 1; return; }
    qs_restored = 1;
    if(BR.ncmd > 0 || BR.sent_id > 0) return;   /* the person has already acted: their queue wins */
    if(newcur < 0 && cur >= 0 && n > 0){ /* the saved playing song is gone: keep the place by position */ newcur = cur < n ? cur : n - 1; }
    if(BR.n > 0 && BR.cur >= 0){   /* the player already plays something (a UI restart): restore only if that song is in the saved list */
        int pid = BR.it[BR.cur].id, at = -1; for(int i = 0; i < n; i++) if(ids[i] == pid && (at < 0 || (newcur >= 0 && abs(i - newcur) < abs(at - newcur)))) at = i;
        if(at < 0) return; newcur = at;
    } else if(BR.n > 0) return;
    q_load(&BR, ids, n, newcur, rep, shf);
    qs_hash_last = qs_hash(); fprintf(stderr, "u2queue restored n=%d cur=%d\n", BR.n, BR.cur); fflush(stderr);
}
static uint32_t br_uid(int i);
static int br_cmd(int op, uint32_t uid, uint32_t anchor, int arg);
static void br_pump(void){
    static int started; static uint32_t lcur; static int ln = -1; static uint32_t lgen = ~0u; static q_player lastp;
    if(!started){ started = 1; q_init(&BR); ap_load(); BR.autoplay = AP_ON != 0; qs_t0 = lv_tick_get(); }
    {   /* Play Mode (Settings) is mirrored into the queue: the player runs Sequential under the window, so shuffle and repeat-all are the queue's job */
        static int pm_seen = -1, pm_rest; int wm = cfg_get_int("work_mode", 0);
        if(wm != pm_seen || (qs_restored && !pm_rest)){
            pm_seen = wm; if(qs_restored) pm_rest = 1;
            int ws = wm == 1, wr = wm == 3 ? QR_ALL : QR_OFF;
            if(wm != 2 && wm != 4){
                if((BR.shuffle != 0) != ws){ q_cmd c = { QC_SHUFFLE, 0, 0, ws, 0 }; q_submit(&BR, c, lv_tick_get()); }
                if(BR.repeat != wr){ q_cmd c = { QC_REPEAT, 0, 0, wr, 0 }; q_submit(&BR, c, lv_tick_get()); }
            }
        }
    }
    { extern int scanner_flac_repair_pass(void); static uint32_t lfr; uint32_t nfr = lv_tick_get(); if(nfr - lfr >= 3000){ lfr = nfr; (void)scanner_flac_repair_pass(); { extern int scanner_flac_repair_notice(void); if(ui_screen_backlight_on() && scanner_flac_repair_notice()) u2_toast_err_pub(51, "FLACs missing length: Settings > Library > Repair FLAC"); } } }   /* FLAC headers that wait for a lit panel and a charged battery: one every 3 s */
    q_player p; br_player(&p);
    { extern int ipc_player_mode(void); static int lpm = -2; int pm = ipc_player_mode(); if(pm != lpm){ fprintf(stderr, "u2mode: player work mode now %d (8 = Local, 10 = AirPlay, -1 = none seen) source_mode=%d\n", pm, ui_get_source_mode()); fflush(stderr); lpm = pm; } }
    if(lastp.have && !p.have){ fprintf(stderr, "u2end pos=%ld dur=%ld pcm=%d cur=%d n=%d\n", lastp.pos_ms, lastp.dur_ms, ui_local_pcm_running(), BR.cur, BR.n); fflush(stderr); }
    if(lastp.have && p.have && lastp.id != p.id) fprintf(stderr, "u2adv song changed: left id=%d at pos=%ld of dur=%ld (%ld ms before its end)\n", lastp.id, lastp.pos_ms, lastp.dur_ms, lastp.dur_ms - lastp.pos_ms);
    { long pm; unsigned rx; if(g_sk_tgt >= 0 && lv_tick_get() - g_sk_t > 2500 && p.have && ipc_get_position(&pm, &rx)){ long now_pos = pm + (long)(lv_tick_get() - rx), want = g_sk_tgt + (long)(lv_tick_get() - g_sk_t); fprintf(stderr, "u2seek landed: asked %ld ms, player is at %ld ms, wanted about %ld (error %+ld ms)\n", g_sk_tgt, now_pos, want, now_pos - want); g_sk_tgt = -1; } }
    lastp = p;
    {   /* the transport sees what the player and the audio device are doing; it decides when it is safe to send, and what to do about a silent change */
        int want = BR.sent_id > 0 ? BR.sent_id : (BR.cur >= 0 && BR.cur < BR.n ? BR.it[BR.cur].id : 0);
        int unl = BR.sent_id > 0 && BR.resent && (int32_t)(lv_tick_get() - BR.sent_t) > 1500 && p.id != BR.sent_id;
        tx_obs ob; tx_hw_obs(&ob, want, unl); tx_tick(&TX, &ob, lv_tick_get()); br_sent();
        static unsigned rp; if(TX.n_replay != rp){ rp = TX.n_replay; BR.sent_t = lv_tick_get(); }   /* the song was asked for again: the brain waits for it afresh */
    }
    q_tick(&BR, &p, lv_tick_get(), &BR_OUT); sc_poll();
    thumb_warm();
    { static uint32_t lt; uint32_t nw = lv_tick_get(); if(nw - lt >= 1000){ lt = nw; time_t tt = time(NULL); struct tm tm; localtime_r(&tt, &tm);   /* the one clock: DATA's time follows the wall clock every second, whatever screen is up */
      if(tm.tm_min != DATA.min || tm.tm_hour != DATA.hour){ DATA.hour = tm.tm_hour; DATA.min = tm.tm_min; u2_clock_refresh(); } } }
    { static uint32_t lw; if(BR.sent_id > 0 && (int32_t)(lv_tick_get() - BR.sent_t) > 1500 && lv_tick_get() - lw > 1500){ lw = lv_tick_get(); { track_state_t ws; ipc_get_state(&ws); fprintf(stderr, "u2queue waiting id=%d (%s) player id=%d (%s) have=%d busy=%d\n", BR.sent_id, song_path_cached(BR.sent_id), p.id, ws.path, p.have, p.busy); fflush(stderr); } } }
    BR_HAVE = p.have || BR.sent_id > 0;
    uint32_t cu = q_cur_uid(&BR);
    if(cu != lcur){ lcur = cu; if(BR.cur >= 0) ap_note(BR.it[BR.cur].id); ap_fill(0); }
    else if(BR.n != ln) ap_fill(0);
    { static int lc = -2, lnn = -1; if(BR.cur != lc || BR.n != lnn){ lc = BR.cur; lnn = BR.n; fprintf(stderr, "u2q state cur=%d n=%d id=%d foreign=%d player id=%d have=%d busy=%d\n", BR.cur, BR.n, BR.cur >= 0 ? BR.it[BR.cur].id : 0, BR.foreign, p.id, p.have, p.busy); fflush(stderr); } }
    { static unsigned ld; if(BR.n_drop != ld){ ld = BR.n_drop; fprintf(stderr, "u2cmd DROPPED (held too long) zone=%d busy=%d sent_id=%d pending=%d\n", BR.zone, p.busy, BR.sent_id, ui_play_pending()); fflush(stderr); } }
    if(!qs_restored && (int32_t)(lv_tick_get() - qs_t0) > 2500 && (int32_t)(lv_tick_get() - qs_next_try) >= 0) qs_restore();
    if(qs_restored){
        if(BR.gen != qs_gen_seen){ qs_gen_seen = BR.gen; qs_dirty = 1; qs_dirty_t = lv_tick_get(); }
        if(qs_dirty && lv_tick_get() - qs_dirty_t > 2000 && BR.zone == QZ_OPEN){ if(qs_save()) qs_dirty = 0; else qs_dirty_t = lv_tick_get(); }
    }
    { static unsigned le; if(BR.n_end != le){ le = BR.n_end; u2_toast_pub("End of queue"); fprintf(stderr, "u2queue end: next pressed with nothing left (Auto Play off)\n"); fflush(stderr); } }
    { static uint32_t lt50; if(qs_restored && BR.cur > 50 && lv_tick_get() - lt50 > 300){ lt50 = lv_tick_get(); br_cmd(QC_REMOVE, br_uid(0), 0, 0); } }   /* history keeps the last 50 played songs: the 51st above the playing one leaves */
    ln = BR.n;
    if(BR.gen != lgen){ lgen = BR.gen; light_refresh(); u2_chrome_sync(); if(screen_current() == SCR_U2NOW) u2_now_refresh(); if(u2_queue_active()) u2_queue_refresh(); }
}
static int br_cmd(int op, uint32_t uid, uint32_t anchor, int arg);
static int br_cmd(int op, uint32_t uid, uint32_t anchor, int arg){ fprintf(stderr, "u2cmd op=%d arg=%d\n", op, arg); fflush(stderr); q_cmd c = { op, uid, anchor, arg, 0 }; int ok = q_submit(&BR, c, lv_tick_get()); if(!ok){ fprintf(stderr, "u2queue command %d refused\n", op); fflush(stderr); } br_pump(); return ok; }
static int br_many(int op, const int *ids, int n){ if(n > 200) n = 200; int ok = q_submit_many(&BR, op, ids, n, lv_tick_get()); br_pump(); return ok; }
static uint32_t br_uid(int i){ return i >= 0 && i < BR.n ? BR.it[i].uid : 0; }
static int br_base(void){ return BR.cur < 0 ? 0 : BR.cur + 1; }   /* the first up-next row */

/* ---- what the screens ask for ------------------------------------------------------------------------------------- */
static void a_song(int i){ if(i >= 0 && i < DATA.n_songs) br_cmd(QC_PLAY, 0, 1, sng_id[i]); }   /* plays at once; the player's own list carries on behind it when the queue runs out */
static int alb_icmp(const void *a, const void *b){ int x = *(const int *)a, y = *(const int *)b; return strcasecmp(SNG[x].title, SNG[y].title); }
static int album_ids(int ai, int *ids, int cap){
    int n = 0;
    if(ai < 0){   /* an artist: every song of theirs, A to Z (the order the artist page lists them) */
        static int ix[HUB_SNG];
        for(int i = 0; i < DATA.n_songs && n < cap; i++) if(-ai - 1 < DATA.n_artists && cr_has(SNG[i].artist, DATA.artists[-ai - 1].name)) ix[n++] = i;
        qsort(ix, n, sizeof ix[0], alb_icmp);
        for(int k = 0; k < n; k++) ids[k] = sng_id[ix[k]];
        return n;
    }
    for(int i = 0; i < DATA.n_songs && n < cap; i++)
        if(SNG[i].ai == ai) ids[n++] = sng_id[i];
    return n;
}
static void a_qadd(int i){ if(i >= 0 && i < DATA.n_songs) br_cmd(BR_HAVE ? QC_ADD : QC_PLAY, 0, 0, sng_id[i]); }
static void a_qnext(int i){ if(i >= 0 && i < DATA.n_songs) br_cmd(BR_HAVE ? QC_ADD_NEXT : QC_PLAY, 0, 0, sng_id[i]); }
static void a_qadd_album(int ai){ int ids[HUB_SNG], n = album_ids(ai, ids, HUB_SNG); if(n) br_many(BR_HAVE ? QC_ADD_MANY : QC_PLAY_LIST, ids, n); }
static void a_qnext_album(int ai){ int ids[HUB_SNG], n = album_ids(ai, ids, HUB_SNG); if(n) br_many(BR_HAVE ? QC_ADD_NEXT_MANY : QC_PLAY_LIST, ids, n); }
static void a_play_album(int ai, int shuf){
    int ids[HUB_SNG], n = album_ids(ai, ids, HUB_SNG); if(!n) return;
    sc_album_play(ai);
    if(shuf) for(int i = n - 1; i > 0; i--){ int j = rand() % (i + 1), t = ids[i]; ids[i] = ids[j]; ids[j] = t; }
    br_many(QC_PLAY_LIST, ids, n);
}
static void a_ql_clear(int next_only){ br_cmd(QC_CLEAR, 0, 0, next_only ? 1 : 0); }

/* the queue screen: [played][playing][up next] is the one list, so a row number is a list position */
static int a_uh_n(void){ return BR.cur < 0 ? 0 : BR.cur + (BR_HAVE ? 0 : 1); }   /* with nothing playing, the song that last played is history */
static int a_uh_get(int k){ return k >= 0 && k < a_uh_n() ? vs_idx(BR.it[k].id) : -1; }
static int a_uq_n(void){ return BR.n - br_base(); }
static int a_uq_get(int k){ int j = br_base() + k; return k >= 0 && j < BR.n ? vs_idx(BR.it[j].id) : -1; }
static uint32_t a_q_uid(int kind, int k){ if(kind == 0) return k >= 0 && k < a_uh_n() ? br_uid(k) : 0; if(kind == 1) return q_cur_uid(&BR); int j = br_base() + k; return k >= 0 && j < BR.n ? br_uid(j) : 0; }
static void a_uh_play(int k){ if(k >= 0 && k < a_uh_n()) br_cmd(QC_GO, br_uid(k), 0, 0); }
static void a_uq_play(int k){ int j = br_base() + k; if(k >= 0 && j < BR.n) br_cmd(QC_GO, br_uid(j), 0, 0); }
static void a_uq_remove(int k){ int j = br_base() + k; if(k >= 0 && j < BR.n) br_cmd(QC_REMOVE, br_uid(j), 0, 0); }
static void a_uq_move(int k, int to){
    int b = br_base(), n = BR.n - b; if(k < 0 || k >= n || to < 0 || to >= n || k == to) return;
    uint32_t anchor = to > k ? br_uid(b + to) : (to == 0 ? (BR.cur >= 0 ? br_uid(BR.cur) : 0) : br_uid(b + to - 1));
    br_cmd(QC_MOVE, br_uid(b + k), anchor, 0);
}
static void a_ql_tap(int k){ if(k >= 0 && k < BR.n) br_cmd(QC_GO, br_uid(k), 0, 0); }   /* the playing row restarts the song */
static void a_ql_remove(int k){ if(k >= 0 && k < BR.n) br_cmd(QC_REMOVE, br_uid(k), 0, 0); }   /* removing the playing row skips it */
static void a_ql_copy_next(int k){ if(k >= 0 && k < BR.n) br_cmd(BR_HAVE ? QC_ADD_NEXT : QC_PLAY, 0, 0, BR.it[k].id); }
static void a_ql_move(int k, int to){
    if(k < 0 || k >= BR.n || to < 0 || to >= BR.n || k == to) return;
    br_cmd(QC_MOVE, br_uid(k), to == 0 ? 0 : (k < to ? br_uid(to) : br_uid(to - 1)), 0);
}

/* ---- Auto Play: the suggestions. The generator only proposes; the brain keeps the list and promotes the top one when the end is near ---------------------------- */
extern void u2_toast_pub(const char *msg);
static void ap_load(void){ if(AP_LOADED) return; AP_LOADED = 1; FILE *f = fopen("/usr/data/ui2_ap", "r"); if(f){ int a, b; if(fscanf(f, "%d %d", &a, &b) == 2){ AP_ON = a != 0; AP_MODE = b >= 0 && b <= 2 ? b : 0; } fclose(f); } }
static void ap_save(void){ FILE *f = fopen("/usr/data/ui2_ap", "w"); if(f){ fprintf(f, "%d %d\n", AP_ON, AP_MODE); fclose(f); } }
static int ap_seen(int id){ for(int k = 0; k < PLN; k++) if(PL[k] == id) return 1; for(int k = 0; k < BR.cur && k < BR.n; k++) if(BR.it[k].id == id) return 1; return 0; }
static void ap_note(int id){ if(id <= 0 || ap_seen(id)) return; if(PLN == 400){ memmove(PL, PL + 1, 399 * sizeof PL[0]); PLN--; } PL[PLN++] = id; }
static int au_has(int id){ for(int k = 0; k < AUN; k++) if(AU[k] == id) return 1; return 0; }
static void au_mark(int id){ if(au_has(id)) return; if(AUN == 64){ memmove(AU, AU + 1, 63 * sizeof AU[0]); AUN--; } AU[AUN++] = id; }
static const char *alb_genre_of(int i){ int ai = SNG[i].ai; return ai >= 0 && ai < DATA.n_albums && DATA.albums[ai].genre ? DATA.albums[ai].genre : ""; }
/* one song, weighted by the mode: auto leans to the playing artist, then genre; random is flat; artist is that artist only (when it runs out: auto's weights, before anything repeats).
 * It reads the WHOLE library (mdb_song), not the first HUB_SNG songs the screens hold: a playing song past that cap used to lose its artist, and artist mode turned into random. */
static const mdb_song_t *ap_song(int id){ int N = mdb_song_count(); for(int i = 0; id > 0 && i < N; i++){ const mdb_song_t *s = mdb_song(i); if(s && s->id == id) return s; } return NULL; }
#define APC 120
/* two songs share an artist when ANY credit of the first is a credit of the second ("A; B" shares with "A" and with "B"); same rule as the artist pages */
static int ap_share(const char *a, const char *b){
    if(!a[0] || !b[0]) return 0;
    char tk[8][MDB_STR]; int n = cr_split(a, &tk[0][0], 8, MDB_STR); if(n > 8) n = 8;
    for(int i = 0; i < n; i++) if(tk[i][0] && cr_has(b, tk[i])) return 1;
    return 0;
}
static int ap_pick(int cur, const int *have, int nh){
    int N = mdb_song_count(); if(N <= 0) return 0;
    const mdb_song_t *c = ap_song(cur); int m = AP_MODE, relax = 0;   /* relax: artist mode may repeat that artist's songs before it ever leaves the artist */
    static const float XW[3] = { 8, 3, 1 };
    for(int pass = 0; pass < 4; pass++){
        int cl[3][APC], seen[3] = { 0, 0, 0 }, kept[3] = { 0, 0, 0 };   /* three weight classes (same artist, same genre, the rest), each a fair random sample of its songs */
        for(int i = 0; i < N; i++){
            const mdb_song_t *s = mdb_song(i); if(!s || s->id <= 0 || s->id == cur) continue;
            int k = 2;
            if(c){ int sa = ap_share(c->artist, s->artist) || (c->artist_group[0] && !strcmp(s->artist_group, c->artist_group)), sg = c->genre[0] && !strcmp(s->genre, c->genre);
                if(m == 0) k = sa ? 0 : sg ? 1 : 2; else if(m == 2){ if(!sa) continue; } }
            seen[k]++;
            if(kept[k] < APC) cl[k][kept[k]++] = s->id; else { int j = rand() % seen[k]; if(j < APC) cl[k][j] = s->id; }
        }
        int cid[3 * APC], k2 = 0; float cw[3 * APC], tot = 0;
        for(int k = 0; k < 3; k++){
            float w = kept[k] ? XW[k] * (float)seen[k] / (float)kept[k] : 0;   /* a sample stands for the whole class: its weight is scaled back up */
            for(int i = 0; i < kept[k]; i++){
                int id = cl[k][i]; if((!relax && ap_seen(id)) || q_has_id(id)) continue;
                int h = 0; for(int j = 0; j < nh && !h; j++) if(have[j] == id) h = 1; if(h) continue;
                float f = 1.f + 1.5f * sc_score(&SC, SC_SONG, (uint32_t)id); if(f < 0.1f) f = 0.1f;   /* songs the person picks come up more, songs they skip less */
                cid[k2] = id; cw[k2] = w * f; tot += w * f; k2++;
            }
        }
        if(tot > 0){ float r = (rand() % 100000) / 100000.f * tot; for(int i = 0; i < k2; i++){ if(r < cw[i]) return cid[i]; r -= cw[i]; } return cid[k2 - 1]; }
        if(AP_MODE == 2 && pass == 0){ relax = 1; continue; }   /* the artist has nothing unplayed left: play the artist again, not another artist */
        if(AP_MODE == 2 && pass == 1){ relax = 0; m = 0; continue; }
        relax = 0; PLN = 0; ap_note(cur); m = AP_MODE;   /* everything has played: start the session's list over */
    }
    return 0;
}
static int ap_cur(void){ return BR.cur >= 0 ? BR.it[BR.cur].id : 0; }
static void ap_fill(int toast){
    ap_load(); if(!AP_ON){ q_set_suggestions(&BR, NULL, 0); return; }
    if(DATA.n_songs <= 0){   /* after a restart the library may not have been ready when the UI started: load it now (not more than every 3 s) */
        static uint32_t lr; if(!lr || lv_tick_get() - lr > 3000){ lr = lv_tick_get(); full_refresh(); fprintf(stderr, "u2auto library loaded on demand: %d songs\n", DATA.n_songs); fflush(stderr); }
        if(DATA.n_songs <= 0) return; }
    int cur = ap_cur(); if(cur < 0) cur = 0;   /* nothing known to be playing (just after a restart): the list is still filled, with no bias */
    int ids[UAMAX], n = 0; for(int k = 0; k < BR.sgn && n < UAMAX; k++) ids[n++] = BR.sg[k];
    static char ua_art[96]; { const mdb_song_t *cs = ap_song(cur); const char *ar = cs ? cs->artist : "";   /* artist mode follows the playing artist: another artist playing means the list starts over */
        if(AP_MODE == 2 && n > 0 && strcmp(ar, ua_art)){ fprintf(stderr, "u2auto artist changed: list rebuilt\n"); fflush(stderr); n = 0; }
        snprintf(ua_art, sizeof ua_art, "%s", ar); }
    ap_note(cur); for(int k = 0; k < n; ){ if(ids[k] == cur || ap_seen(ids[k]) || q_has_id(ids[k])){ memmove(ids + k, ids + k + 1, (n - k - 1) * sizeof ids[0]); n--; } else k++; }
    int before = n; while(n < UAMAX){ int id = ap_pick(cur, ids, n); if(id <= 0) break; ids[n++] = id; au_mark(id); }
    if(n == before && n < UAMAX){ static uint32_t lw; if(lv_tick_get() - lw > 10000){ lw = lv_tick_get(); fprintf(stderr, "u2auto fill found nothing: songs=%d cur=%d played=%d\n", DATA.n_songs, cur, PLN); fflush(stderr); } }
    if(n != before){ fprintf(stderr, "u2auto fill mode=%d +%d (now %d)\n", AP_MODE, n - before, n); fflush(stderr); }
    q_set_suggestions(&BR, ids, n);
    if(toast && n > before){ char b[40]; snprintf(b, sizeof b, "Autoplay added %d songs", n - before); u2_toast_pub(b); }
}
static int a_ap_on(void){ ap_load(); return AP_ON; }
static void a_ap_set(int on){ ap_load(); AP_ON = on != 0; ap_save(); br_cmd(QC_AUTOPLAY, 0, 0, AP_ON); if(!AP_ON) q_set_suggestions(&BR, NULL, 0); else ap_fill(0); fprintf(stderr, "u2auto %s\n", AP_ON ? "on" : "off"); fflush(stderr); }
static int a_ap_mode(void){ ap_load(); return AP_MODE; }
static int a_ap_set_mode(int m){ ap_load(); if(m < 0 || m > 2) return 0; AP_MODE = m; ap_save(); q_set_suggestions(&BR, NULL, 0); if(AP_ON) ap_fill(0); fprintf(stderr, "u2auto mode=%d\n", m); fflush(stderr); return BR.sgn; }
static int a_ua_n(void){ return AP_ON ? BR.sgn : 0; }
static int a_ua_get(int k){ return k >= 0 && k < BR.sgn ? vs_idx(BR.sg[k]) : -1; }
static int a_au_song(int si){ return si >= 0 && si < HUB_SNG && sng_id[si] > 0 && au_has(sng_id[si]); }
/* op 1: queue suggestion k at position `pos` of Up Next; any other op: dismiss it (it is not suggested again this session) */
static int a_ua_act(int k, int op, int pos){
    if(k < 0 || k >= BR.sgn) return 0; int id = BR.sg[k];
    if(op == 1){
        int b = br_base(), n = BR.n - b; if(pos < 0 || pos > n) pos = n;
        uint32_t anchor = pos == 0 ? (BR.cur >= 0 ? br_uid(BR.cur) : 0) : br_uid(b + pos - 1);
        br_cmd(QC_SG_QUEUE, 0, anchor, id); au_mark(id);
    } else { ap_note(id); br_cmd(QC_SG_DISMISS, 0, 0, id); }
    fprintf(stderr, "u2auto %s id=%d pos=%d\n", op == 1 ? "queued" : "dismissed", id, pos); fflush(stderr);
    ap_fill(0); return 1;
}
/* a tap on a suggestion: it plays now (the song it replaces becomes history); a second tap on a row that is already gone does nothing */
static int a_ua_play(int si){
    if(si < 0 || si >= DATA.n_songs) return 0; int id = sng_id[si], k = -1;
    for(int i = 0; i < BR.sgn; i++) if(BR.sg[i] == id){ k = i; break; }
    if(k < 0) return 0;
    br_cmd(QC_SG_PLAY, 0, 0, id); fprintf(stderr, "u2auto tap id=%d\n", id); fflush(stderr);
    return 1;
}
static void a_toggle(void){
    hold_play_until = 0;
    tx_pause(&TX, DATA.playing, lv_tick_get());
    pend_play = DATA.playing ? 0 : 1; pend_pt = lv_tick_get();   /* the screen shows the new state at once; the player's own state catches up in a moment */
    light_refresh(); u2_chrome_sync(); if(screen_current() == SCR_U2NOW) u2_now_refresh();
}
static void a_next(void){ br_cmd(QC_NEXT, 0, 0, 0); }   /* the queue decides; with nothing queued it hands over to the player's own next */
static void a_prev(void){ br_cmd(QC_PREV, 0, 0, 0); }   /* the song that played before this one; with no history the player's own previous */
static void a_np(void){ screen_show(SCR_NOWPLAYING); }
static void a_seek(int pct){
    track_state_t st; ipc_get_state(&st); long t = 0;
    fprintf(stderr, "u2seek pct=%d pos=%ld dur=%ld\n", pct, (long)st.position_ms, (long)st.duration_ms); fflush(stderr);
    if(st.duration_ms > 0 && tx_seek(&TX, (long)st.duration_ms, pct, &t, lv_tick_get())){
        if(DATA.playing) hold_play_until = lv_tick_get() + 1500;
        g_sk_tgt = t; g_sk_t = lv_tick_get();
    }
}
static void a_seek_ms(long ms){
    track_state_t st; ipc_get_state(&st); long t = 0;
    if(st.duration_ms > 0 && tx_seek_ms(&TX, (long)st.duration_ms, ms, &t, lv_tick_get())){
        if(DATA.playing) hold_play_until = lv_tick_get() + 1500;
        g_sk_tgt = t; g_sk_t = lv_tick_get();
    }
}
static void a_queue(void){ u2dev_open_queue(); }
/* the player's own queue (it owns the order): row 0 = the playing song, then what follows */
static void a_qprep(void){
    track_state_t st; ipc_get_state(&st); QN = 0;
    if(!st.have_track || !st.path[0]){ DATA.q_n = 0; return; }
    int more = 0, mode = ui_play_mode_now();
    int n = mode < 0 ? -1 : mdb_upnext(mode == 1, st.pos_id, st.path, QR, QMAX + 1, &more);
    if(n <= 0){   /* the player has no list for this source (folder / USB / last song): the playing song alone is still a queue */
        const char *ti = ipc_display_title(&st);
        snprintf(QR[0].title, sizeof QR[0].title, "%s", ti && ti[0] ? ti : "Untitled"); snprintf(QR[0].artist, sizeof QR[0].artist, "%s", st.artist);
        snprintf(QR[0].path, sizeof QR[0].path, "%s", st.path); QR[0].dur_ms = (int)st.duration_ms; QR[0].ord = 0; n = 1;
    }
    if(n > QMAX) n = QMAX;
    for(int i = 0; i < n; i++){
        int rgb = mdb_song_accent(QR[i].path);
        mkg(QG[i], rgb > 0 ? (uint32_t)rgb : name_rgb(QR[i].title), QR[i].path);
        QALB[0] = 0;
        if(i == 0){ char ar[MDB_STR]; mdb_song_meta_by_path(QR[0].path, QALB, sizeof QALB, ar, sizeof ar); }
        SNG[QB + i] = (u2_song){ QR[i].title, QR[i].artist, i == 0 ? QALB : "", QR[i].dur_ms / 1000, QG[i], 0, -1 };
    }
    QN = n; DATA.q_from = QB; DATA.q_n = n;
}
static void a_qjump(int row){ if(row <= 0 || row >= QN) return; int id = path_id(QR[row].path); if(id > 0) br_cmd(QC_PLAY, 0, 1, id); }   /* a row of the player's own list: the brain plays that song, and the player's list carries on behind it */
static void a_back(void){ screen_back(); }
void u2dev_open_debug(void);
static const u2_act ACT = { a_menu, a_album, a_artist, a_song, a_toggle, a_prev, a_next, a_np, a_seek, a_queue, a_back, u2dev_open_debug, a_qprep, a_qjump, a_open_genre, a_genre_songs, a_usb_state, a_usb_toggle, a_usb_modes, a_qadd, a_qadd_album, a_uq_n, a_uq_get, a_uq_remove, a_uq_move, a_uq_play, a_qnext, a_qnext_album, a_play_album, a_uh_n, a_uh_get, a_uh_play, a_ql_move, a_ql_tap, a_ql_remove, a_ql_copy_next, a_ap_on, a_ap_set, a_ap_mode, a_ap_set_mode, a_ua_n, a_ua_get, a_au_song, a_ua_act, a_ua_play, a_ql_clear, a_q_uid, a_seek_ms };

/* sharp cover for the Now Playing backdrop: the stock pipeline (saver.c) decodes a 360x360 copy on a worker thread while a consumer wants it */
/* The lock screen choice (0 = stock saver as configured, 1 = Now Playing, 2 = full image/GIF), from /usr/data/ui2_lock ("np" | "img" | "off"). Absent = Now Playing.
 * Re-read at most every 1.5 s so the main loop can ask freely. */
int u2dev_lock_mode(void){
    static int v = 1; static uint32_t at; static int init;
    if(!u2dev_enabled()) return 0;
    if(init && lv_tick_elaps(at) < 1500) return v;
    init = 1; at = lv_tick_get(); v = 1;
    FILE *f = fopen("/usr/data/ui2_lock", "r");
    if(f){ char b[16] = {0}; if(fgets(b, sizeof b, f)){ if(!strncmp(b, "off", 3)) v = 0; else if(!strncmp(b, "img", 3)) v = 2; } fclose(f); }
    return v;
}
lv_obj_t *u2dev_lock_build(lv_obj_t *parent){
    lv_obj_t *bx = lv_obj_create(parent); lv_obj_remove_style_all(bx);
    lv_obj_set_size(bx, lv_pct(100), lv_pct(100)); lv_obj_set_pos(bx, 0, 0); lv_obj_remove_flag(bx, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    u2_lock_create(bx);
    return bx;
}
int u2dev_lock_stale(void){ return u2_lock_stale(); }
void u2dev_lock_tick(void){ u2_lock_tick(); }
void u2dev_lock_hint(lv_obj_t *p){ u2_lock_hint(p); }
void u2dev_mouse_nav(void){ if(u2dev_enabled()) u2_mouse_nav(); }
void u2dev_lock_hint_show(void){ u2_lock_hint_show(); }
void u2dev_lock_hint_drag(int dy){ u2_lock_hint_drag(dy); }
int u2dev_wants_sharp(void){ return u2dev_enabled() && screen_current() == SCR_U2NOW; }
const lv_image_dsc_t *u2dev_hi(void){ if(BR.sent_id > 0) return NULL; return u2dev_wants_sharp() ? sharp_cover_get() : NULL; }   /* while a chosen song is only pending, the player's sharp cover is still the old song's */
void u2dev_sharp_changed(void){ if(u2dev_enabled()) u2_now_set_hi(u2dev_hi()); }
void u2dev_init(void){ DATA.now = -1; u2_set_data(&DATA); u2_set_actions(&ACT); full_refresh(); albumwall_prewarm_seed(); }
/* called on every show of a ui2 screen (screenmgr) and by the 1 s tick below */
void u2dev_refresh(int which){
    static int cur_scr = -1, prev_scr = -1; if(which != cur_scr){ prev_scr = cur_scr; cur_scr = which; }   /* where we came from: swiping left from Now Playing opens the menu on Now Playing */
    { int bp = batt_pct(); if(bp >= 0) DATA.batt = bp; }   /* every screen starts from the same battery reading */
    if(which != SCR_HOME) u2_menu_leave();
    if(which == SCR_U2HUB){ full_refresh(); u2_hub_refresh(); }
    else if(which == SCR_HOME){ light_refresh(); u2_menu_home(prev_scr == SCR_U2NOW || prev_scr == SCR_NOWPLAYING); u2_menu_refresh(); }
    else if(which == SCR_U2NOW){ light_refresh(); u2_now_refresh(); sharp_cover_request(); }
    else if(which == SCR_U2GENRES){ full_refresh(); rebuild(SCR_U2GENRES); u2_genres_create(screen_get_root(SCR_U2GENRES)); }
    else if(which == SCR_U2USB){ u2_usb_refresh(); }
    else if(which == SCR_U2THEMES){ u2_themes_refresh(); }
    else if(which == SCR_U2SET){ u2_set_refresh(); }
}
static lv_timer_t *g_tick;
/* every 250 ms: the player's state goes into the queue brain, which moves the cursor, hands over at a song's end, and tops the suggestions up */
static void uq_watch(void){
    br_pump();
    static uint32_t lf; ap_load(); if(AP_ON && BR.sgn < UAMAX && lv_tick_get() - lf > 2500){ lf = lv_tick_get(); ap_fill(0); }   /* a list that came up short (just after a restart) is topped up again */
}
static void br_cb(lv_timer_t *t){ (void)t; uq_watch(); }   /* 10 times a second: the protective window is half a second, so the brain must look often */
/* every 30 ms: when the output goes silent and when it sounds again, so a hand-over gap shows in the log (u2pcm) */
static void gap_cb(lv_timer_t *t){
    (void)t; static int last = -1; static uint32_t lt; int r = ui_local_pcm_running(); if(r == last) return;
    uint32_t now = lv_tick_get();
    if(last == 1 && !r) lt = now;
    else if(last == 0 && r && lt){
        unsigned sil = (unsigned)(now - lt); int ours = g_play_sent_t && (int32_t)(g_play_sent_t - (lt - 1500)) >= 0 && (int32_t)(now - g_play_sent_t) >= 0;
        if(ours) fprintf(stderr, "u2gap silent=%u ms via=%s (sound came %u ms after the play command, which came %d ms after the silence began)\n", sil, g_play_sent_ho ? "handover" : "play", (unsigned)(now - g_play_sent_t), (int)(g_play_sent_t - lt));
        else fprintf(stderr, "u2gap silent=%u ms via=firmware-or-resume (no play command from the queue)\n", sil);
        fflush(stderr); }
    last = r;
}
extern int u2_art_poll(void); extern void u2_now_unstick(void);
int u2dev_pos(long *ms, unsigned *rx){ return ipc_get_position(ms, rx); }
static void watch_cb(lv_timer_t *t){
    (void)t;
    if(!ui_screen_backlight_on()) return;
    if(screen_current() == SCR_U2NOW){   /* Now Playing follows the player's position and play state within a quarter second */
        u2_now_lyrics_tick(); lyrsvc_tick();   /* the lyrics for the playing track (found here, shown by the island once it can) */
        static int lp = -1, lt = -1; track_state_t st; ipc_get_state(&st);
        long pm; unsigned rx; int play = ui_view_playing(); long ex = st.position_ms; if(ipc_get_position(&pm, &rx)){ ex = pm; if(play){ int32_t el = (int32_t)(lv_tick_get() - rx); if(el < 0) el = 0; if(el > 1500) el = 1500; ex += el; } }
        int pos = (int)(ex / 1000);
        if(pos != lp || play != lt){ lp = pos; lt = play; u2dev_refresh(SCR_U2NOW); }
    }
}   /* 4 times a second: Up Next must take over the moment a song ends, not up to a second later */
static int g_resync;   /* the track changed while the panel was dark: the screen is brought up to date on wake */
static void tick(lv_timer_t *t){
    (void)t; int s = screen_current(); int dark = !ui_screen_backlight_on();   /* dark: the panel is off, so nothing visual is refreshed (g_resync catches it up on wake); the data, the queue brain and the played list still are */
    if(!dark){ static unsigned ag; static uint32_t at; unsigned g = artcache_gen();   /* a cover that has just been decoded replaces its placeholder */
      if(g != ag || lv_tick_get() - at > 4000){ ag = g; at = lv_tick_get(); u2_art_poll(); } }
    if(s == SCR_U2NOW) u2_now_unstick();
    static int pre; (void)pre;
    {   /* the playing track changed (or playback started / stopped): refresh the state, and the mini player + island art, on whatever screen is up */
        static char sp[256]; track_state_t st; ipc_get_state(&st);    const char *np = st.have_track ? st.path : "";
        static char lastp[256];   /* the last song that really played: the player drops its track while it rebuilds its list (Up Next hand-over, a tap), so the song before the gap still goes to the played list */
        if(strcmp(sp, np) || (g_resync && !dark)){ int chg = strcmp(sp, np) != 0; int resync = g_resync && !dark; if(!dark) g_resync = 0;
            int edge = (!sp[0]) != (!np[0]); if(chg){ if(np[0]) snprintf(lastp, sizeof lastp, "%s", np); if(!edge && DATA.playing){ pend_play = 1; pend_pt = lv_tick_get(); } }   /* a song changing over keeps showing play: the player blinks through paused while it loads the next one */
 if(chg){ snprintf(sp, sizeof sp, "%s", np); light_refresh(); }
            if(dark){ g_resync = 1; } else {
            u2_chrome_sync(); if(s == SCR_U2NOW) u2_now_refresh();
            if(u2_queue_active()) u2_queue_refresh();
            if(resync){ if(s == SCR_HOME) u2_menu_refresh(); else if(s == SCR_U2HUB) u2_hub_refresh(); else if(s == SCR_U2GENRES) u2dev_refresh(SCR_U2GENRES); }
            else if(!edge && s == SCR_HOME) u2_menu_refresh();   /* a song changing over updates the menu's island and mini art too, not only the first start */
            if(edge){   /* something started (or stopped) playing: the Now Playing island appears (or goes) on the menu screens */
                if(s == SCR_HOME) u2_menu_refresh(); else if(s == SCR_U2HUB) u2_hub_refresh(); else if(s == SCR_U2GENRES) u2dev_refresh(SCR_U2GENRES);
            } } }
    }
    if(!dark){   /* the colours: each screen says whose art they come from (the playing song, an album / artist page, the carousel's centred album); the theme eases there */
        u2_theme_page(s == SCR_U2ALBUM ? 1 : (s == SCR_U2ARTIST || s == SCR_U2ALIST) ? 2 : s == SCR_U2HUB ? 3 : 0);
        u2_theme_tick(); }
    {   /* coasting like iOS: a fling carries as far as it is fast (the stock default stops short); stock screens keep their own */
        static int thr = -1; int want = (s == SCR_U2ARTIST || s == SCR_U2ALIST || s == SCR_U2ALBUM) ? 3 : (s == SCR_HOME || (s >= SCR_U2HUB && s <= SCR_U2THEMES)) ? 5 : 10;   /* artist / album pages: a long glide, a fast fling carries far, a slow drag barely coasts */
        if(want != thr){ thr = want; for(lv_indev_t *d = lv_indev_get_next(NULL); d; d = lv_indev_get_next(d)) if(lv_indev_get_type(d) == LV_INDEV_TYPE_POINTER) lv_indev_set_scroll_throw(d, (uint8_t)want); } }
    watch_cb(t);
}
/* power log: every 30 s one line with the gauge's raw numbers and what the Disc was doing, so a battery test (screen off, playing, a given output) can be read off the log
 * afterwards: grep u2pwr /usr/data/diskos_boot.log. The gauge nodes are read raw because which of them reports the discharge current is a thing to find out on the device. */
static long pw_read(const char *node){ char p[96]; snprintf(p, sizeof p, "/sys/class/power_supply/cw221X-bat/%s", node); FILE *f = fopen(p, "r"); if(!f) return -999999; long v = -999999; if(fscanf(f, "%ld", &v) != 1) v = -999999; fclose(f); return v; }
static void pw_cb(lv_timer_t *t){
    (void)t; static long n;
    fprintf(stderr, "u2pwr #%ld cap=%ld volt=%ld cur=%ld temp=%ld screen=%d play=%d scr=%d t=%u\n", n++, pw_read("capacity"), pw_read("voltage_now"), pw_read("current_now"), pw_read("temp"),
        ui_screen_backlight_on(), DATA.playing, screen_current(), (unsigned)lv_tick_get()); fflush(stderr);
}
static lv_timer_t *g_watch_tm;
/* the Now Playing position follower has nothing to show while the panel is dark (the queue brain, the song-end gap log and the play-state tick keep running) */
void u2dev_dark(int dark){ if(!g_watch_tm) return; if(dark) lv_timer_pause(g_watch_tm); else lv_timer_resume(g_watch_tm); }
void u2dev_start_tick(void){
    tx_hw_init(&TX, br_win, NULL);   /* before any screen can ask for anything */
    if(!g_ap_bg) g_ap_bg = lv_timer_create(artpic_bg, 20000, NULL);
    if(!g_tick){ g_tick = lv_timer_create(tick, 250, NULL); lv_timer_create(gap_cb, 30, NULL); g_watch_tm = lv_timer_create(watch_cb, 50, NULL); lv_timer_create(br_cb, 100, NULL); lv_timer_create(pw_cb, 30000, NULL); } }   /* 4 times a second: Up Next takes over the moment a song ends, and the play state follows the player closely */

/* ---- album / artist / queue pages (rebuilt on every open) and the screen launcher ------------------------------- */
void u2dev_open_album(int i){
    if(i < 0 || i >= DATA.n_albums){ return; }
    rebuild(SCR_U2ALBUM); u2_album_create(screen_get_root(SCR_U2ALBUM), i); screen_show(SCR_U2ALBUM);
}
void u2dev_open_artist(int i){
    if(i < 0 || i >= DATA.n_artists){ return; }
    artpic_request(i);
    rebuild(SCR_U2ARTIST); u2_artist_create(screen_get_root(SCR_U2ARTIST), i); screen_show(SCR_U2ARTIST);
}
void u2dev_open_alist(int ri, int kind){   /* an artist's top songs (kind 0) or albums (kind 1) as a full list */
    if(ri < 0 || ri >= DATA.n_artists){ return; }
    rebuild(SCR_U2ALIST); u2_alist_create(screen_get_root(SCR_U2ALIST), ri, kind); screen_show(SCR_U2ALIST);
}
void u2dev_open_queue(void){
    u2_queue_open();   /* an overlay on the top layer, not a screen */
}
void u2dev_open_genre(int i){
    if(i < 0 || i >= DATA.n_genres) return;
    rebuild(SCR_U2GENRE); u2_genre_create(screen_get_root(SCR_U2GENRE), i); screen_show(SCR_U2GENRE);
}
void u2dev_open_usb(void){ screen_show(SCR_U2USB); }
void u2dev_open_debug(void){ screen_show(SCR_U2DEBUG); }

enum { L_MENU, L_COVERS, L_ARTISTS, L_SONGS, L_NOW, L_QUEUE, L_ALBUM, L_ARTIST, L_STOCKQ, L_GENRES, L_GENRE, L_USB, L_COUNT };
static const char *L_NAME[L_COUNT] = { "Menu", "Music: Covers", "Music: Artists", "Music: Songs", "Now Playing", "Queue", "Album page", "Artist page", "Stock Up Next", "Genres", "Genre page", "USB DAC" };
static void launch_cb(lv_event_t *e){
    int k = (int)(intptr_t)lv_event_get_user_data(e);
    switch(k){
    case L_MENU: screen_show(SCR_HOME); break;
    case L_COVERS: case L_ARTISTS: case L_SONGS: u2_hub_set_tab(k == L_SONGS ? 3 : k - L_COVERS); screen_show(SCR_U2HUB); u2dev_refresh(SCR_U2HUB); break;
    case L_NOW: screen_show(SCR_NOWPLAYING); break;
    case L_QUEUE: u2dev_open_queue(); break;
    case L_ALBUM: u2dev_open_album(0); break;
    case L_ARTIST: u2dev_open_artist(0); break;
    case L_STOCKQ: screen_show(SCR_UPNEXT); break;
    case L_GENRES: screen_show(SCR_U2GENRES); break;
    case L_GENRE: u2dev_open_genre(0); break;
    case L_USB: screen_show(SCR_U2USB); break;
    }
}
void u2dev_debug_create(lv_obj_t *root){
    static const uint32_t K_DBG_BG = 0x15161b, K_DBG_MUTE = 0xa3a8c0, K_DBG_BTN = 0x25283a, K_DBG_TX = 0xf0f1f6;
    lv_obj_set_style_bg_color(root, theme_color_from_rgb(K_DBG_BG), 0); lv_obj_set_style_bg_opa(root, LV_OPA_COVER, 0);
    lv_obj_t *t = lv_label_create(root); lv_label_set_text(t, "ui2 screens");
    lv_obj_set_style_text_color(t, theme_color_from_rgb(K_DBG_MUTE), 0); lv_obj_set_style_text_font(t, TF(UI_16), 0);
    lv_obj_align(t, LV_ALIGN_TOP_MID, 0, 20);
    lv_obj_t *sc = lv_obj_create(root); lv_obj_remove_style_all(sc);
    lv_obj_set_pos(sc, 40, 50); lv_obj_set_size(sc, 280, 290); lv_obj_set_scroll_dir(sc, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(sc, LV_SCROLLBAR_MODE_OFF);
    for(int i = 0; i < L_COUNT; i++){
        lv_obj_t *b = lv_obj_create(sc); lv_obj_remove_style_all(b);
        lv_obj_set_size(b, 280, 40); lv_obj_set_pos(b, 0, i * 46);
        lv_obj_set_style_radius(b, 8, 0); lv_obj_set_style_bg_color(b, theme_color_from_rgb(K_DBG_BTN), 0); lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
        lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE); lv_obj_clear_flag(b, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_event_cb(b, launch_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        lv_obj_t *l = lv_label_create(b); lv_label_set_text(l, L_NAME[i]);
        lv_obj_set_style_text_color(l, theme_color_from_rgb(K_DBG_TX), 0); lv_obj_set_style_text_font(l, TF(UI_18), 0);
        lv_obj_align(l, LV_ALIGN_LEFT_MID, 14, 0);
    }
    lv_obj_t *pad = lv_obj_create(sc); lv_obj_remove_style_all(pad); lv_obj_set_size(pad, 4, 4); lv_obj_set_pos(pad, 0, L_COUNT * 46 + 40);
}

/* the screen woke (main.c): the queue closes (it may describe a song that is long gone), and everything re-reads what is really playing */
void u2dev_on_wake(void){
    if(!u2dev_enabled()) return;
    u2_queue_close_now();
    DATA.now_ser++; light_refresh(); u2_chrome_sync();
    if(screen_current() == SCR_U2NOW) u2_now_refresh();
}
