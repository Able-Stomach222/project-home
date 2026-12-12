/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "ui2_pick.h"
#include <math.h>

void pk_seed(pk_ctx *c, uint32_t seed){ c->rng = seed ? seed : 0x9e3779b9u; for(int i = 0; i < 4; i++) pk_rand(c); }
float pk_rand(pk_ctx *c){ uint32_t x = c->rng; x ^= x << 13; x ^= x >> 17; x ^= x << 5; c->rng = x; return (x >> 8) * (1.f / 16777216.f); }
static float pk_gauss(pk_ctx *c){ float u = pk_rand(c); if(u < 1e-6f) u = 1e-6f; return sqrtf(-2.f * logf(u)) * cosf(6.2831853f * pk_rand(c)); }
void pk_note(pk_ctx *c, uint32_t artist){
    if(c->nrecent == PK_RECENT){ for(int i = 1; i < PK_RECENT; i++) c->recent[i - 1] = c->recent[i]; c->nrecent--; }
    c->recent[c->nrecent++] = artist;
}
static int recent_has(const pk_ctx *c, uint32_t a){ for(int i = 0; i < c->nrecent; i++) if(c->recent[i] == a) return 1; return 0; }

/* Beta(up + 2, dn + 2) approximated by a normal: mean (up+2)/(n+4), spread sqrt(m(1-m)/(n+5)). Wide for little evidence, tight for a lot. */
float pk_draw(const pk_cand *s, pk_ctx *c){
    float n = (float)s->up + s->dn, m = ((float)s->up + 2.f) / (n + 4.f), sd = sqrtf(m * (1.f - m) / (n + 5.f));
    float q = m + sd * pk_gauss(c); if(q < 0.f) q = 0.f; if(q > 1.f) q = 1.f;
    /* the cooldown is a penalty, not a factor: the winner is the best of many draws, so a favourite only loses its place if it drops clearly below them */
    float pen = 0.f;
    if(s->last){ float age = c->now > s->last ? (float)(c->now - s->last) : 0.f; pen = .6f * expf(-age / (float)PK_COOL_S); if(age > 60.f * 86400.f && m > .6f) q += .08f; }   /* a liked song not heard for two months comes back a little sooner */
    return q - pen;
}

static int fresh(const pk_cand *s){ return s->plays < PK_FRESH; }

int pk_pick(const pk_cand *s, int n, pk_ctx *c, int *discovery){
    if(discovery) *discovery = 0;
    if(n <= 0) return -1;
    int want_disc = pk_rand(c) < c->discovery, nf = 0, nd = 0;
    for(int i = 0; i < n; i++) if(fresh(&s[i])) nf++;
    int disc = want_disc && nf > 0;
    /* is there any candidate whose artist is not in the recent list (inside the chosen pool)? if not, the rule is waived */
    for(int i = 0; i < n; i++) if((!disc || fresh(&s[i])) && !recent_has(c, s[i].artist)) nd++;
    int best = -1; float bv = -1.f;
    for(int i = 0; i < n; i++){
        if(disc && !fresh(&s[i])) continue;
        if(nd && recent_has(c, s[i].artist)) continue;
        float v = disc ? (.55f + .45f * s[i].aff) * (.6f + .4f * pk_rand(c)) * (s[i].last ? .5f : 1.f)   /* discovery: lean towards liked artists and albums, with a dice roll so it is never the same few */
                       : pk_draw(&s[i], c);
        if(v > bv){ bv = v; best = i; }
    }
    if(best < 0) best = 0;
    if(discovery) *discovery = disc;
    return best;
}

int pk_rank(const pk_cand *s, int n, pk_ctx *c, int k, int *out, int *disc){
    int got = 0; if(k > n) k = n;
    unsigned char used[8192] = {0}; if(n > 8192) n = 8192;
    int nd = (int)lrintf(c->discovery * k); if(c->discovery > 0.f && nd < 1 && k >= 4) nd = 1;
    /* the favourites first, then the discovery slots at the end */
    for(int j = 0; j < k - nd && got < k; j++){
        int b = -1; float bv = -1.f;
        for(int i = 0; i < n; i++){ if(used[i]) continue; float v = pk_draw(&s[i], c); if(v > bv){ bv = v; b = i; } }
        if(b < 0) break;
        used[b] = 1; out[got] = b; if(disc) disc[got] = 0; got++;
    }
    for(int j = 0; j < nd && got < k; j++){
        int b = -1; float bv = -1.f;
        for(int i = 0; i < n; i++){ if(used[i] || !fresh(&s[i])) continue; float v = (.55f + .45f * s[i].aff) * (.6f + .4f * pk_rand(c)); if(v > bv){ bv = v; b = i; } }
        if(b < 0) break;
        used[b] = 1; out[got] = b; if(disc) disc[got] = 1; got++;
    }
    for(int j = got; j < k; j++){   /* not enough fresh songs: fill with favourites */
        int b = -1; float bv = -1.f;
        for(int i = 0; i < n; i++){ if(used[i]) continue; float v = pk_draw(&s[i], c); if(v > bv){ bv = v; b = i; } }
        if(b < 0) break;
        used[b] = 1; out[got] = b; if(disc) disc[got] = 0; got++;
    }
    return got;
}

void pk_fade(uint16_t *up, uint16_t *dn, uint32_t idle_days){
    float f = powf(.5f, (float)idle_days / 180.f);
    *up = (uint16_t)lrintf(*up * f); *dn = (uint16_t)lrintf(*dn * f);
}
