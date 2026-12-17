/* SPDX-License-Identifier: GPL-3.0-or-later */
/* flacfix.h - fills in the length of a FLAC whose header says "0 samples" (what streaming encoders such as ffmpeg write), so the stock player,
 * which plays by that header, can play it. Five bytes of STREAMINFO are rewritten in place: the audio, tags and everything else stay as they were.
 * It only runs on the Disc, with the setting "flac_repair" on (Settings > Library; OFF by default, it changes the user's files), and it stops the moment the panel goes dark (the power button) or the
 * battery is at 20% or below off the charger; the file is simply left alone and tried again on the next scan. */
#ifndef FLACFIX_H
#define FLACFIX_H
#include <stdio.h>
#include <stdint.h>
#include <unistd.h>
#include <string.h>
#include <strings.h>
extern int ui_screen_backlight_on(void) __attribute__((weak));
extern int cfg_get_int(const char *key, int def) __attribute__((weak));
static int ff_battery_ok(void){
    int cap = 100; char st[24] = "";
    FILE *f = fopen("/sys/class/power_supply/cw221X-bat/capacity", "r"); if(f){ if(fscanf(f, "%d", &cap) != 1) cap = 100; fclose(f); }
    f = fopen("/sys/class/power_supply/cw221X-bat/status", "r"); if(f){ if(fscanf(f, "%23s", st) != 1) st[0] = 0; fclose(f); }
    if(cap > 20) return 1;
    return st[0] == 'C' || st[0] == 'F';   /* Charging / Full */
}
static int g_ff_seen, g_ff_said;   /* files that need the repair and did not get it (setting off, or the write failed) */
#define FF_PENDING "/usr/data/flac_repair_pending"
static int ff_guards(void){ return ui_screen_backlight_on() && ff_battery_ok(); }
static void ff_defer(const char *path){ FILE *p = fopen(FF_PENDING, "a"); if(p){ fprintf(p, "%s\n", path); fclose(p); } }
/* MP3: a Xing/Info tag that promises a frame count and carries 0 (what an encoder writing to a pipe leaves behind) makes a player show no length. The frame count (and the byte
 * count, when the tag has that field) is counted off the file and written into the tag's own fields: 4 or 8 bytes in place, the audio and tags stay as they were.
 * 1 = filled in, 0 = nothing to do, -1 = not allowed right now, -2 = write failed. */
static int ff_is_mp3(const char *path){ size_t n = strlen(path); return n > 4 && (!strcasecmp(path + n - 4, ".mp3")); }
static int mp3fix_file(FILE *f, const char *path){
    off_t fsz = ad_size(f); if(fsz < 2048) return 0;
    off_t start = ad_skip_id3(f, fsz), end = fsz; unsigned char tg[3];
    if(fsz >= 128 && ad_read_at(f, fsz - 128, tg, 3) && !memcmp(tg, "TAG", 3)) end = fsz - 128;
    ad_mpa m; off_t fr = ad_mpa_sync(f, start, end, &m); if(fr < 0 || m.layer != 3) return 0;
    int side = m.ver == 1 ? (m.mono ? 17 : 32) : (m.mono ? 9 : 17); unsigned char x[16];
    off_t xo = fr + 4 + (m.crc ? 2 : 0) + side; if(xo + 16 > fr + m.len || !ad_read_at(f, xo, x, 16)) return 0;
    if(memcmp(x, "Xing", 4) && memcmp(x, "Info", 4)) return 0;
    uint32_t flags = ad_be32(x + 4); if(!(flags & 1) || ad_be32(x + 8) != 0) return 0;   /* only the "promised, but empty" case: nothing is ever moved */
    if(!cfg_get_int("flac_repair", 0)){ g_ff_seen++; return 0; }
    if(!ff_guards()) return -1;
    uint32_t frames = 0; off_t pos = fr;   /* the first frame is the tag's own: it is not audio */
    unsigned char h[4]; ad_mpa a;
    while(pos + 4 <= end && frames < 400000){
        if(!ad_read_at(f, pos, h, 4) || !ad_mpa_hdr(h, &a) || a.ver != m.ver || a.sr != m.sr) break;
        if(pos != fr) frames++;
        pos += a.len;
        if((frames & 2047) == 2047 && !ff_guards()) return -1;
    }
    if(frames < 10) return 0;
    unsigned char nw[8]; off_t wl = 4; nw[0] = (unsigned char)(frames >> 24); nw[1] = (unsigned char)(frames >> 16); nw[2] = (unsigned char)(frames >> 8); nw[3] = (unsigned char)frames;
    if((flags & 2) && ad_be32(x + 12) == 0){ uint32_t by = (uint32_t)(pos - fr - m.len); nw[4] = (unsigned char)(by >> 24); nw[5] = (unsigned char)(by >> 16); nw[6] = (unsigned char)(by >> 8); nw[7] = (unsigned char)by; wl = 8; }
    FILE *w = fopen(path, "r+b"); if(!w) return 0;
    int ok = fseeko(w, xo + 8, SEEK_SET) == 0 && fwrite(nw, 1, (size_t)wl, w) == (size_t)wl && fflush(w) == 0 && fsync(fileno(w)) == 0;
    unsigned char chk[8]; if(ok) ok = fseeko(w, xo + 8, SEEK_SET) == 0 && fread(chk, 1, (size_t)wl, w) == (size_t)wl && !memcmp(chk, nw, (size_t)wl);
    fclose(w);
    fprintf(stderr, "flacfix: mp3 %s frames=%u\n", ok ? "header filled in" : "write failed", frames); fflush(stderr);
    return ok ? 1 : -2;
}
/* writes the length into the header of `path` (f: an open read handle on it). 1 = filled in, 0 = nothing to do, -1 = wanted but not allowed right now (dark panel / low battery) */
static int flacfix_file(FILE *f, const char *path){
    if(ff_is_mp3(path)) return mp3fix_file(f, path);
    off_t fsz = ad_size(f), at = 0; unsigned long long ts = 0;
    if(fsz < 64 || !ad_flac_repairable(f, fsz, &at, &ts)) return 0;
    if(!cfg_get_int("flac_repair", 0)){ g_ff_seen++; return 0; }   /* repair is off: only note that such a file exists, so the user can be told once */
    if(!ff_guards()) return -1;                                   /* the power button was pressed, or the battery is low: leave it for later */
    FILE *w = fopen(path, "r+b"); if(!w) return 0;
    unsigned char old[5], nw[5];
    if(fseeko(w, at, SEEK_SET) != 0 || fread(old, 1, 5, w) != 5 || (old[0] & 0x0f) || old[1] || old[2] || old[3] || old[4]){ fclose(w); return 0; }
    nw[0] = (unsigned char)((old[0] & 0xf0) | ((ts >> 32) & 0x0f)); nw[1] = (unsigned char)(ts >> 24); nw[2] = (unsigned char)(ts >> 16); nw[3] = (unsigned char)(ts >> 8); nw[4] = (unsigned char)ts;
    int ok = fseeko(w, at, SEEK_SET) == 0 && fwrite(nw, 1, 5, w) == 5 && fflush(w) == 0 && fsync(fileno(w)) == 0;
    unsigned char chk[5]; if(ok) ok = fseeko(w, at, SEEK_SET) == 0 && fread(chk, 1, 5, w) == 5 && !memcmp(chk, nw, 5);
    fclose(w);
    fprintf(stderr, "flacfix: %s samples=%llu\n", ok ? "header filled in" : "write failed", ts); fflush(stderr);
    return ok ? 1 : -2;
}
/* scanner: f is its read handle for `path` */
static int flacfix_try(FILE *f, const char *path){
    if(!ui_screen_backlight_on || !cfg_get_int) return 0;   /* not on the Disc */
    int r = flacfix_file(f, path);
    if(r == -1) ff_defer(path);
    if(r == -2) g_ff_seen++;
    return r > 0;
}
/* one file of the waiting list per call; run from the UI's tick while the panel is lit */
static int flacfix_pass(void){
    if(!ui_screen_backlight_on || !cfg_get_int || !cfg_get_int("flac_repair", 0) || !ff_guards()) return 0;
    FILE *p = fopen(FF_PENDING, "r"); if(!p) return 0;
    static char lines[64][1024]; int n = 0;
    while(n < 64 && fgets(lines[n], sizeof lines[n], p)){ size_t l = strlen(lines[n]); while(l && (lines[n][l-1] == '\n' || lines[n][l-1] == '\r')) lines[n][--l] = 0; if(l) n++; }
    fclose(p);
    if(n == 0){ unlink(FF_PENDING); return 0; }
    int r = 0; FILE *f = fopen(lines[0], "rb");
    if(f){ r = flacfix_file(f, lines[0]); fclose(f); }
    if(r == -1) return 0;                                          /* blocked again: keep the list as it is */
    if(r == -2) g_ff_seen++;
    if(n == 1){ unlink(FF_PENDING); return 1; }
    p = fopen(FF_PENDING ".tmp", "w"); if(!p) return 0;
    for(int i = 1; i < n; i++) fprintf(p, "%s\n", lines[i]);
    fclose(p); rename(FF_PENDING ".tmp", FF_PENDING);
    return 1;
}
#endif
