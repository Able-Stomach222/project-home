/* SPDX-License-Identifier: GPL-3.0-or-later */
/* ui2_pick: what to play next. Pure logic, no firmware calls; Auto Play, shuffle and the speed dial all ask this one module.
 *
 *  - Thompson sampling: each candidate's up/down counts give a range of plausible quality (wide for a song heard twice, narrow for one heard fifty
 *    times). One value is drawn from each range and the highest draw wins, so proven songs win most picks and thinly-heard songs win some, without a
 *    separate exploration rule.
 *  - Cooldown: a draw loses a penalty that fades over about a day after the song last played, so favourites rotate instead of repeating.
 *  - Discovery: a fixed share of picks comes only from songs heard fewer than PK_FRESH times, leaning towards artists and albums the person likes.
 *  - Diversity: the same artist is not picked again within PK_RECENT picks while another artist is available.
 * The caller supplies the candidates, the clock and the random seed, so the same inputs always give the same answer (and tests can replay history). */
#ifndef UI2_PICK_H
#define UI2_PICK_H
#include <stdint.h>

#define PK_RECENT 5          /* artists remembered for the diversity rule */
#define PK_FRESH 3           /* a song heard fewer times than this is a discovery candidate */
#define PK_COOL_S (30 * 3600) /* the cooldown penalty fades with this time constant (30 h) */

typedef struct {
    uint16_t up, dn;         /* this song's own points */
    uint16_t plays;          /* times it was played at all */
    uint32_t last;           /* wall time (s) of the last play; 0 = never */
    uint32_t artist;         /* any stable 32-bit key (a hash of the artist name) */
    float    aff;            /* -1..1 : how much the person likes this song's artist and album (from the album/artist scores); 0 = unknown */
} pk_cand;

typedef struct {
    uint32_t now;            /* wall time (s) */
    float    discovery;      /* 0..1 : share of picks that are discovery picks */
    uint32_t rng;            /* xorshift state; never 0 (pk_seed fixes it) */
    uint32_t recent[PK_RECENT]; int nrecent;   /* artist keys of the last picks, newest last */
} pk_ctx;

void  pk_seed(pk_ctx *c, uint32_t seed);
void  pk_note(pk_ctx *c, uint32_t artist);                        /* record a pick for the diversity rule */
float pk_rand(pk_ctx *c);                                         /* 0..1 */
float pk_draw(const pk_cand *s, pk_ctx *c);                       /* the sampled, cooled-down quality of one candidate */
int   pk_pick(const pk_cand *s, int n, pk_ctx *c, int *discovery); /* the index to play next, -1 when n == 0; *discovery = 1 when it was a discovery pick */
int   pk_rank(const pk_cand *s, int n, pk_ctx *c, int k, int *out, int *disc);   /* k distinct indices, best first (the dial); disc[i] marks discovery slots */
void  pk_fade(uint16_t *up, uint16_t *dn, uint32_t idle_days);    /* old points slowly lose weight (half-life ~180 days) */
#endif
