/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 diskOS contributors */
#ifndef PLAYLOG_H
#define PLAYLOG_H
/* The listening log: the one record of what was played, kept on the Disc (/usr/data/plays.log). Recaps, the algorithm and the
 * companion-service dump all READ this file through playlog_scan(); nothing else keeps its own play counts.
 *
 * One tab-separated line per listening:  ts  kind  listened_s  dur_s  src  artist  title  album  path
 *   ts        unix seconds when the song started
 *   kind      P = a play (heard long enough to count, the Last.fm rule)   S = a skip (left it after 5 s or more, before that)
 *   src       L local, C cast
 * Lines starting with # are comments. A P line is written the moment the song counts, so a power cut loses nothing. */
#include "ipc.h"
#include <stddef.h>

#define PLAYLOG_MIN_MS 5000          /* shorter than this is a flick through the list, not a listening */
long playlog_threshold_ms(long dur_ms);   /* the "counted" rule: more than 30 s long, heard min(half, 4 min). 0 = can never count. Last.fm uses the same one. */

void playlog_init(void);
void playlog_watch_view(const track_state_t *st, int playing, int cast);   /* once a second, same inputs as the Last.fm watcher */

typedef struct {
    long ts; char kind; int listened_s, dur_s; char src;
    char artist[160], title[256], album[160], path[256];
} playlog_rec_t;
/* Calls cb for every record with since <= ts < until (until 0 = no end), oldest first. cb returns nonzero to stop. Returns records visited, -1 if no log. */
int playlog_scan(long since, long until, int (*cb)(const playlog_rec_t *r, void *ctx), void *ctx);
long playlog_bytes(void);
#endif
