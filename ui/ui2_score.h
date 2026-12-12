/* SPDX-License-Identifier: GPL-3.0-or-later */
/* ui2_score: what the person's own choices say about a song or an album. Pure logic, no firmware calls.
 *
 * A point UP is a deliberate choice: a tap that plays it (song list, album page, artist page, the queue).
 * A point DOWN is a rejection: a skip before the song is mostly over, a delete from the queue, a move above the playing song, a dismissed suggestion.
 * The score is not the percentage: it is (up - down) / (up + down + SC_PRIOR), so the amount of evidence counts.
 *   1 skip, nothing else   -> -0.20      25 skips, nothing else -> -0.86      (same 100% skipped, very different certainty)
 *   1 tap, nothing else    ->  0.20      25 taps, nothing else  ->  0.86
 * Songs and albums are separate lists. A key is any 32-bit value the caller chooses (a song id, a hash of an album name). */
#ifndef UI2_SCORE_H
#define UI2_SCORE_H
#include <stdint.h>

#define SC_MAX 4096
#define SC_PRIOR 4.0f
enum { SC_SONG, SC_ALBUM, SC_KINDS };

typedef struct { uint32_t k; uint16_t up, dn; } sc_rec;
typedef struct { sc_rec r[SC_KINDS][SC_MAX]; int n[SC_KINDS]; unsigned gen; } sc_t;

void  sc_init(sc_t *s);
void  sc_add(sc_t *s, int kind, uint32_t key, int up);                  /* up = 1: a point up, up = 0: a point down */
void  sc_set(sc_t *s, int kind, uint32_t key, int up, int dn);          /* restore a saved record */
int   sc_counts(const sc_t *s, int kind, uint32_t key, int *up, int *dn);   /* 1 = a record exists */
float sc_score(const sc_t *s, int kind, uint32_t key);                  /* -1 .. 1; 0 for a key never seen */
uint32_t sc_hash(const char *text);                                     /* a stable key for a name (FNV-1a) */
#endif
