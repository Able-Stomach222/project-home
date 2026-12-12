/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <string.h>
#include "ui2_score.h"

void sc_init(sc_t *s){ memset(s, 0, sizeof *s); }

static int find(const sc_t *s, int kind, uint32_t key){ for(int i = 0; i < s->n[kind]; i++) if(s->r[kind][i].k == key) return i; return -1; }

static int slot(sc_t *s, int kind, uint32_t key){
    int i = find(s, kind, key); if(i >= 0) return i;
    if(s->n[kind] < SC_MAX){ i = s->n[kind]++; s->r[kind][i] = (sc_rec){ key, 0, 0 }; return i; }
    int w = 0; for(int j = 1; j < SC_MAX; j++) if(s->r[kind][j].up + s->r[kind][j].dn < s->r[kind][w].up + s->r[kind][w].dn) w = j;   /* full: the record with the least evidence makes room */
    s->r[kind][w] = (sc_rec){ key, 0, 0 }; return w;
}

void sc_add(sc_t *s, int kind, uint32_t key, int up){
    if(kind < 0 || kind >= SC_KINDS) return;
    sc_rec *r = &s->r[kind][slot(s, kind, key)];
    if(up){ if(r->up < 60000) r->up++; } else { if(r->dn < 60000) r->dn++; }
    s->gen++;
}

void sc_set(sc_t *s, int kind, uint32_t key, int up, int dn){
    if(kind < 0 || kind >= SC_KINDS) return;
    sc_rec *r = &s->r[kind][slot(s, kind, key)];
    r->up = (uint16_t)(up < 0 ? 0 : up > 60000 ? 60000 : up); r->dn = (uint16_t)(dn < 0 ? 0 : dn > 60000 ? 60000 : dn);
    s->gen++;
}

int sc_counts(const sc_t *s, int kind, uint32_t key, int *up, int *dn){
    if(kind < 0 || kind >= SC_KINDS) return 0;
    int i = find(s, kind, key); if(i < 0){ if(up) *up = 0; if(dn) *dn = 0; return 0; }
    if(up) *up = s->r[kind][i].up; if(dn) *dn = s->r[kind][i].dn; return 1;
}

float sc_score(const sc_t *s, int kind, uint32_t key){
    int u, d; if(!sc_counts(s, kind, key, &u, &d)) return 0;
    return (float)(u - d) / ((float)(u + d) + SC_PRIOR);
}

uint32_t sc_hash(const char *t){ uint32_t h = 2166136261u; while(t && *t){ h ^= (uint8_t)*t++; h *= 16777619u; } return h; }
