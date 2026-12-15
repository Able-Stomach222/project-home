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
/* writes the length into the header of `path` (f: an open read handle on it). 1 = filled in, 0 = nothing to do, -1 = wanted but not allowed right now (dark panel / low battery) */
static int flacfix_file(FILE *f, const char *path){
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
