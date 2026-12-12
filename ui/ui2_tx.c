/* SPDX-License-Identifier: GPL-3.0-or-later */
/* ui2_tx: the transport, the one writer to the player. See ui2_tx.h for the rules. */
#include <stdio.h>
#include <string.h>
#include "ui2_tx.h"

static void lg(tx_t *t, const char *m){ if(t->io && t->io->log) t->io->log(t->io->u, m); }

void tx_init(tx_t *t, const tx_io *io){ memset(t, 0, sizeof *t); t->io = io; t->last_rec_t = (uint32_t)0 - TX_RECOVER_GAP_MS; }

int tx_changing(const tx_t *t){ return t->tr || t->route_hold; }

/* the player is quiet: nothing is changing, and no route switch is under way */
static int quiet(const tx_t *t){ return !t->tr && !t->route_hold; }
static int gap_ok(const tx_t *t, uint32_t now){ return !t->have_play || now - t->last_play_t >= TX_GAP_MS; }

static void send_play(tx_t *t, int id, int ho, uint32_t now){
    char b[96]; snprintf(b, sizeof b, "u2tx play id=%d %s", id, ho ? "handover" : "play"); lg(t, b);
    t->have_play = 1; t->last_play_t = now; t->last_id = id; t->last_ho = ho;
    t->paused = 0; t->pause_odd = 0; t->park_wait = 0;     /* a new song means the person wants sound */
    t->n_play++;
    t->io->play(t->io->u, id, ho);
}

static void hold(tx_t *t, int kind, int id, int ho, int dir, uint32_t now, const char *why){
    char b[120]; snprintf(b, sizeof b, "u2tx hold %s id=%d: %s", kind == TXH_PLAY ? "play" : "fw", id, why); lg(t, b);
    t->hk = kind; t->hid = id; t->hho = ho; t->hdir = dir; t->hold_t = now; t->n_hold++;
}

void tx_play(tx_t *t, int id, int handover, uint32_t now){
    if(!quiet(t)){ hold(t, TXH_PLAY, id, handover, 0, now, t->route_hold ? "output route is switching" : "the player is changing song"); return; }
    if(!gap_ok(t, now)){ hold(t, TXH_PLAY, id, handover, 0, now, "too soon after the last play"); return; }
    t->hk = TXH_NONE;
    send_play(t, id, handover, now);
}

void tx_fw(tx_t *t, int dir, uint32_t now){
    if(!quiet(t)){ hold(t, TXH_FW, 0, 0, dir, now, "busy"); return; }
    t->hk = TXH_NONE; t->n_fw++;
    t->paused = 0;
    t->io->fw_step(t->io->u, dir);
}

void tx_park(tx_t *t, int playing, uint32_t now){
    (void)now;
    if(!playing) return;
    t->park_wait = 1;   /* sent from tx_tick on the first quiet tick, and only if the player is still playing then */
}

void tx_pause(tx_t *t, int playing, uint32_t now){
    (void)now;
    t->paused = playing ? 1 : 0;
    if(!quiet(t)){ t->pause_odd ^= 1; return; }   /* kept, counted: two taps cancel */
    t->n_pause++; t->io->pause_toggle(t->io->u);
}

int tx_seek_ms(tx_t *t, long dur_ms, long ms, long *to, uint32_t now){
    (void)now;
    if(!quiet(t) || (!t->last_run && !t->last_pcm_paused)) return 0;
    if(dur_ms <= 0) return 0;
    long x = ms < 0 ? 0 : ms, cap = dur_ms - 1500; if(cap < 0) cap = 0; if(x > cap) x = cap;
    if(to) *to = x;
    t->n_seek++; t->io->seek(t->io->u, x);
    return 1;
}
int tx_seek(tx_t *t, long dur_ms, int pct, long *to, uint32_t now){
    (void)now;
    if(!quiet(t) || (!t->last_run && !t->last_pcm_paused)){
        char b[96]; snprintf(b, sizeof b, "u2tx seek refused: changing=%d audio=%d", tx_changing(t), t->last_run); lg(t, b);
        return 0;
    }
    if(dur_ms <= 0) return 0;
    long x = dur_ms * pct / 100, cap = dur_ms - 1500; if(cap < 0) cap = 0; if(x > cap) x = cap;   /* never into the last 1.5 s: it would just end the song */
    if(to) *to = x;
    t->n_seek++; t->io->seek(t->io->u, x);
    return 1;
}

void tx_route(tx_t *t, int to, uint32_t now){
    char b[64]; snprintf(b, sizeof b, "u2tx route -> %d", to); lg(t, b);
    t->route_hold = 1; t->route_t = now; t->tr = 0; t->recov = 9;   /* the song change that follows a route switch is not a fault */
    t->io->route(t->io->u, to);
}

static void recover_replay(tx_t *t, int id, uint32_t now, const char *why){
    int rc = t->io->recover ? t->io->recover(t->io->u) : -1;
    char b[140]; snprintf(b, sizeof b, "u2tx recover (%s): output set-up redone rc=%d, asking for id=%d again", why, rc, id); lg(t, b);
    t->last_rec_t = now;
    if(rc >= 0){ t->recov++; t->n_replay++; t->tr = 1; t->tr_t = now; send_play(t, id, 0, now); }
}

void tx_tick(tx_t *t, const tx_obs *o, uint32_t now){
    t->last_run = o->pcm_run; t->last_pcm_paused = o->pcm_paused;
    if(o->pcm_run) t->run_t = now;

    /* the route switch ends when the output says idle, and a moment later */
    if(t->route_hold){
        if(o->route_busy) t->route_t = now;
        else if(now - t->route_t >= TX_ROUTE_MS){ t->route_hold = 0; lg(t, "u2tx route settled"); }
        if(o->path && o->path[0]) snprintf(t->path, sizeof t->path, "%s", o->path);   /* the song the route switch ended on is the new baseline, not a change */
        if(t->route_hold) return;
    }

    /* the player's song changed (its own advance, or ours): the change begins */
    if(o->path && o->path[0] && strcmp(t->path, o->path)){
        int first = !t->path[0]; snprintf(t->path, sizeof t->path, "%s", o->path);
        if(!first){ t->tr = 1; t->tr_t = now; t->recov = (now - t->run_t < 6000) ? 0 : 9; }   /* recovery only if sound was playing just before: a change while paused is not a fault */
    }

    if(t->tr){
        if(o->pcm_run && now - t->tr_t >= TX_SETTLE_MS){ char b[80]; snprintf(b, sizeof b, "u2tx settled %ld ms after the change", (long)(now - t->tr_t)); lg(t, b); t->tr = 0; }
        else if(now - t->tr_t >= TX_SILENT_MS){
            char b[160]; snprintf(b, sizeof b, "u2tx SILENT %ld ms after the change (paused by person=%d, pcm paused=%d, recoveries=%d)", (long)(now - t->tr_t), t->paused, o->pcm_paused, t->recov); lg(t, b);
            if(t->io->dump) t->io->dump(t->io->u, "silent");
            t->tr = 0;
            if(t->hk == TXH_NONE && !t->paused && !o->pcm_paused && t->recov < 2 && o->want_id > 0) recover_replay(t, o->want_id, now, "silent");
        }
    }

    if(!quiet(t)) return;

    /* the player is quiet: the one held request goes out, then pause work */
    if(t->hk == TXH_PLAY && gap_ok(t, now)){
        char b[96]; snprintf(b, sizeof b, "u2tx release id=%d after %ld ms held", t->hid, (long)(now - t->hold_t)); lg(t, b);
        int id = t->hid, ho = t->hho; t->hk = TXH_NONE; send_play(t, id, ho, now);
        return;
    }
    if(t->hk == TXH_FW){
        int d = t->hdir; t->hk = TXH_NONE; t->n_fw++; t->paused = 0; t->io->fw_step(t->io->u, d);
        return;
    }
    if(t->hk != TXH_NONE) return;
    if(t->pause_odd & 1){ t->pause_odd = 0; t->n_pause++; t->io->pause_toggle(t->io->u); }
    if(t->park_wait){ t->park_wait = 0; if(o->playing){ t->paused = 1; t->n_pause++; lg(t, "u2tx park: pausing a song nobody queued"); t->io->pause_toggle(t->io->u); } }

    /* a song sent twice that the player never showed: the output set-up has drifted. Redo it once and ask again. */
    if(o->unlanded && o->want_id > 0 && !t->paused && now - t->last_rec_t >= TX_RECOVER_GAP_MS) recover_replay(t, o->want_id, now, "never started");
}
