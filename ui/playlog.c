/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 diskOS contributors */
#include "playlog.h"
#include "config.h"
#include "musicdb.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <time.h>
#include <errno.h>
#include <unistd.h>
#include <sys/stat.h>

#ifndef PLAYLOG_FILE
#define PLAYLOG_FILE "/usr/data/plays.log"
#endif
#define PLAYLOG_CAP   (3L * 1024 * 1024)   /* about 25 000 plays; past this the oldest are dropped down to three quarters of it */
#define PLAYLOG_HEAD  "# ui2 playlog v1\tts\tkind(P play|S skip)\tlistened_s\tdur_s\tsrc(L|C)\tartist\ttitle\talbum\tpath\n"

long playlog_threshold_ms(long dur_ms){
    if(dur_ms <= 30000) return 0;
    return dur_ms / 2 < 240000 ? dur_ms / 2 : 240000;
}

static int g_on = 1;
void playlog_init(void){ g_on = cfg_get_int("playlog", 1) ? 1 : 0; }

/* the one listening being watched */
static struct { int have, cast, logged; long dur_ms, listened_ms, lastpos_ms, start; char path[256], title[256], artist[160], album[160]; } c;

static void san(char *d, const char *s, int cap){ int o = 0; for(int i = 0; s[i] && o < cap - 1; i++){ char ch = s[i]; if(ch == '\t' || ch == '\n' || ch == '\r') ch = ' '; d[o++] = ch; } d[o] = 0; }

/* drop the oldest plays, on a line boundary, once the file passes the cap */
static void trim_if_big(void){
    struct stat st; if(stat(PLAYLOG_FILE, &st) != 0 || st.st_size <= PLAYLOG_CAP) return;
    FILE *in = fopen(PLAYLOG_FILE, "r"); if(!in) return;
    char tmp[sizeof PLAYLOG_FILE + 8]; snprintf(tmp, sizeof tmp, "%s.tmp", PLAYLOG_FILE);
    FILE *out = fopen(tmp, "w"); if(!out){ fclose(in); return; }
    fputs(PLAYLOG_HEAD, out);
    fseek(in, st.st_size - PLAYLOG_CAP * 3 / 4, SEEK_SET);   /* keep the newest three quarters of the cap */ int ch; while((ch = fgetc(in)) != EOF && ch != '\n') {}   /* finish the cut line */
    char buf[4096]; size_t n; int ok = 1;
    while((n = fread(buf, 1, sizeof buf, in)) > 0) if(fwrite(buf, 1, n, out) != n){ ok = 0; break; }
    fflush(out); if(ok && fsync(fileno(out)) != 0) ok = 0;
    fclose(in); if(fclose(out) != 0) ok = 0;
    if(ok) rename(tmp, PLAYLOG_FILE); else unlink(tmp);
}

static int put(char kind, long ts, long listened_ms, long dur_ms, int cast, const char *artist, const char *title, const char *album, const char *path){
    char a[160], t[256], al[160], p[256]; san(a, artist, sizeof a); san(t, title, sizeof t); san(al, album, sizeof al); san(p, path, sizeof p);
    struct stat st; int fresh = stat(PLAYLOG_FILE, &st) != 0 || st.st_size == 0;
    FILE *f = fopen(PLAYLOG_FILE, "a"); if(!f) return -1;
    if(fresh) fputs(PLAYLOG_HEAD, f);
    int rc = fprintf(f, "%ld\t%c\t%ld\t%ld\t%c\t%s\t%s\t%s\t%s\n", ts, kind, listened_ms / 1000, dur_ms / 1000, cast ? 'C' : 'L', a, t, al, p);
    if(fclose(f) != 0 || rc < 0) return -1;
    trim_if_big();
    return 0;
}

static void finish(void){   /* the outgoing listening: a skip if it never counted */
    if(c.have && !c.logged && c.listened_ms >= PLAYLOG_MIN_MS) put('S', c.start, c.listened_ms, c.dur_ms, c.cast, c.artist, c.title, c.album, c.path);
    c.have = 0;
}
static void begin(const track_state_t *st, int cast){
    c.have = 1; c.cast = cast; c.logged = 0; c.dur_ms = st->duration_ms; c.listened_ms = 0; c.lastpos_ms = st->position_ms; c.start = (long)time(NULL);
    snprintf(c.path, sizeof c.path, "%s", st->path); snprintf(c.title, sizeof c.title, "%s", st->title);
    snprintf(c.artist, sizeof c.artist, "%s", st->artist); snprintf(c.album, sizeof c.album, "%s", st->album);
}

void playlog_watch_view(const track_state_t *st, int playing, int cast){
    if(!g_on || !st) return;
    if(st->have_track && !st->title_ready) return;   /* tags still loading: hold, as the Last.fm watcher does */
    int have = st->have_track && st->title[0] && st->artist[0] && !mdb_is_book_path(st->path);   /* audiobooks are not music */
    if(!have){ finish(); return; }
    if(!playing){ if(c.have) c.lastpos_ms = st->position_ms; return; }   /* paused: hold, and a paused seek is not listening */
    if(c.have && !c.cast != !cast && !strcmp(st->path, c.path)){ c.cast = cast; c.lastpos_ms = st->position_ms; return; }   /* local<->cast on one song is one listening */
    if(!c.have || strcmp(st->path, c.path) || strcmp(st->title, c.title) || strcmp(st->artist, c.artist)){ finish(); begin(st, cast); return; }
    long pos = st->position_ms, d = pos - c.lastpos_ms;
    if(d > 0 && d <= 4000) c.listened_ms += d;   /* real playback only: no seeks, no jumps */
    c.lastpos_ms = pos;
    if(st->duration_ms > 0) c.dur_ms = st->duration_ms;
    if(d < -3000 && pos < 3000){ finish(); begin(st, cast); return; }   /* rewound to the start: a new listening */
    long th = playlog_threshold_ms(c.dur_ms);
    if(!c.logged && th > 0 && c.listened_ms >= th && put('P', c.start, c.listened_ms, c.dur_ms, c.cast, c.artist, c.title, c.album, c.path) == 0) c.logged = 1;
}

long playlog_bytes(void){ struct stat st; return stat(PLAYLOG_FILE, &st) == 0 ? (long)st.st_size : 0; }

int playlog_scan(long since, long until, int (*cb)(const playlog_rec_t *, void *), void *ctx){
    FILE *f = fopen(PLAYLOG_FILE, "r"); if(!f) return -1;
    static char line[1100]; int n = 0;
    while(fgets(line, sizeof line, f)){
        if(line[0] == '#' || line[0] == '\n') continue;
        size_t L = strlen(line); if(L && line[L - 1] == '\n') line[--L] = 0; else if(L >= sizeof line - 1){ int ch; while((ch = fgetc(f)) != EOF && ch != '\n') {} continue; }
        char *fld[9]; int k = 0; fld[k++] = line;
        for(char *p = line; *p && k < 9; p++) if(*p == '\t'){ *p = 0; fld[k++] = p + 1; }
        if(k < 9) continue;   /* a torn last line after a power cut */
        playlog_rec_t r; r.ts = atol(fld[0]); r.kind = fld[1][0]; r.listened_s = atoi(fld[2]); r.dur_s = atoi(fld[3]); r.src = fld[4][0];
        if(r.kind != 'P' && r.kind != 'S') continue;
        if(r.ts < since || (until && r.ts >= until)) continue;
        snprintf(r.artist, sizeof r.artist, "%s", fld[5]); snprintf(r.title, sizeof r.title, "%s", fld[6]);
        snprintf(r.album, sizeof r.album, "%s", fld[7]); snprintf(r.path, sizeof r.path, "%s", fld[8]);
        n++; if(cb(&r, ctx)) break;
    }
    fclose(f); return n;
}
