/* SPDX-License-Identifier: GPL-3.0-or-later */
/* ui2_q: the queue brain (see ui2_q.h). */
#include <string.h>
#include "ui2_q.h"
#include "ui2_nowrite.h"

#define TD(a, b) ((int32_t)((a) - (b)))

void q_init(q_t *q){ memset(q, 0, sizeof *q); q->cur = -1; q->next_uid = 1; q->rng = 2463534242u; }

/* ---- small helpers ------------------------------------------------------------------------------------------------ */
static int find_uid(const q_t *q, uint32_t uid){ if(!uid) return -1; for(int i = 0; i < q->n; i++) if(q->it[i].uid == uid) return i; return -1; }
uint32_t q_cur_uid(const q_t *q){ return q->cur >= 0 && q->cur < q->n ? q->it[q->cur].uid : 0; }
static void fix_cur(q_t *q, uint32_t uid){ q->cur = uid ? find_uid(q, uid) : -1; }
static int has_real_next(const q_t *q){ return q->cur >= 0 && q->cur + 1 < q->n; }
static void ev(const q_out *o, int e, int id){ if(o && o->score && id > 0) o->score(o->u, e, id); }
static int sg_find(const q_t *q, int id){ for(int i = 0; i < q->sgn; i++) if(q->sg[i] == id) return i; return -1; }
static void sg_del(q_t *q, int k){ if(k < 0 || k >= q->sgn) return; memmove(q->sg + k, q->sg + k + 1, (q->sgn - k - 1) * sizeof q->sg[0]); q->sgn--; }
static uint32_t rnd(q_t *q){ q->rng ^= q->rng << 13; q->rng ^= q->rng >> 17; q->rng ^= q->rng << 5; return q->rng; }

/* insert a song at index `at` (0..n); returns its index or -1 when the list is full and nothing older can make room */
static int ins(q_t *q, int at, int id){
    uint32_t cu = q_cur_uid(q);
    if(q->n == Q_MAX){
        if(q->cur <= 0) return -1;                    /* full of up-next: refuse rather than drop what is coming */
        memmove(q->it, q->it + 1, (Q_MAX - 1) * sizeof q->it[0]); q->n--; at--; if(at < 0) at = 0;   /* the oldest played song makes room */
    }
    if(at < 0) at = 0;
    if(at > q->n) at = q->n;
    memmove(q->it + at + 1, q->it + at, (q->n - at) * sizeof q->it[0]);
    q->it[at].uid = q->next_uid++; q->it[at].id = id; q->n++;
    fix_cur(q, cu); q->gen++;
    return at;
}
static void del(q_t *q, int i){
    uint32_t cu = q_cur_uid(q);
    memmove(q->it + i, q->it + i + 1, (q->n - i - 1) * sizeof q->it[0]); q->n--;
    if(cu && find_uid(q, cu) < 0) q->cur = -1; else fix_cur(q, cu);
    q->gen++;
}
int q_role(const q_t *q, int i){ return i < q->cur ? -1 : i == q->cur ? 0 : 1; }
int q_next_id(const q_t *q){
    if(q->cur >= 0 && q->cur + 1 < q->n) return q->it[q->cur + 1].id;
    return q->autoplay && q->sgn > 0 ? q->sg[0] : 0;
}

/* ---- where the queue goes after this song ------------------------------------------------------------------------- */
typedef struct { int kind, idx; } q_tgt;                /* kind 0 stop, 1 an existing row, 2 promote the ghost, 3 the player's own order carries on */
static q_tgt target(const q_t *q, int manual){
    q_tgt t = {0, 0};
    if(q->cur < 0){ if(q->n > 0){ t.kind = 1; t.idx = 0; } return t; }
    if(!manual && q->repeat == QR_ONE){ t.kind = 1; t.idx = q->cur; return t; }
    if(q->cur + 1 < q->n){ t.kind = 1; t.idx = q->cur + 1; return t; }
    if(q->repeat == QR_ALL && q->n > 0){ t.kind = 1; t.idx = 0; return t; }       /* repeat wins over Auto Play */
    if(q->autoplay && q->sgn > 0){ t.kind = 2; return t; }
    if(!manual && q->foreign && q->autoplay){ t.kind = 3; return t; }       /* the player started this one: with Auto Play on it knows what follows; with it off nothing joins the queue by itself */
    return t;
}
static int promote(q_t *q){                              /* the ghost becomes a real song at the end of the queue */
    if(q->sgn <= 0) return -1;
    int id = q->sg[0]; sg_del(q, 0);
    return ins(q, q->n, id);
}

/* ---- moving the cursor: the only place it changes ------------------------------------------------------------------ */
static void go(q_t *q, int idx, uint32_t now, const q_out *o, int handover){
    if(idx < 0 || idx >= q->n) return;
    q->cur = idx; q->gen++; q->switch_t = now; q->sw_valid = 1; q->expect_adv = 0; q->foreign = 0;
    q->sent_id = q->it[idx].id; q->sent_t = now; q->resent = 0; q->prepped_for = 0;
    if(o && o->play) o->play(o->u, q->sent_id, handover);
}
/* manual: a Next press (then a queue that has run out hands over to the player's own order); else the song ended */
static void apply_target(q_t *q, q_tgt t, uint32_t now, const q_out *o, int manual){
    if(t.kind == 2){ int i = promote(q); if(i >= 0) go(q, i, now, o, !manual); else t.kind = 0; }
    else if(t.kind == 1) go(q, t.idx, now, o, !manual);
    if(t.kind == 3){ q->expect_adv = 0; return; }
    if(t.kind == 0){ q->expect_adv = 0; if(manual){ if(q->autoplay && q->foreign && o && o->fw) o->fw(o->u, 1); else q->n_end++; } else if(o && o->stop) o->stop(o->u); }
}

/* ---- the player is the truth about what plays; the model is the truth about what we asked for -------------------------- */
#define p_self(x) ((x) != 0)
static void adopt(q_t *q, int id, uint32_t now, int self, int playing, const q_out *o){         /* the player is on a song the model did not choose */
    int best = -1;
    for(int i = q->cur + 1; i < q->n && best < 0; i++) if(q->it[i].id == id) best = i;
    for(int i = q->cur - 1; i >= 0 && best < 0; i--) if(q->it[i].id == id) best = i;
    int fresh = best < 0;
    if(fresh && !q->autoplay && q->cur >= 0 && p_self(self)){   /* Auto Play is off: a song nobody queued does not join the queue */
        if(q->parked_id == id && !playing) return;
        if(q->parked_id != id){ q->parked_id = id; if(o && o->park) o->park(o->u); return; }
        /* parked and now playing again: the person chose it */
    }
    q->parked_id = 0;
    if(fresh) best = ins(q, q->cur < 0 ? q->n : q->cur + 1, id);
    if(best < 0) return;
    if(fresh) q->foreign = 1;
    int k = sg_find(q, id); if(k >= 0) sg_del(q, k);
    q->cur = best; q->gen++; q->switch_t = now; q->sw_valid = 1; q->expect_adv = 0; q->sent_id = 0; q->prepped_for = 0;
}
static void reconcile(q_t *q, const q_player *p, uint32_t now, const q_out *o){
    if(!p->have || p->id <= 0) return;
    if(q->cur >= 0 && p->id == q->it[q->cur].id){ q->sent_id = 0; return; }
    if(q->sent_id){                                      /* our own command is on its way: the player still shows the song before */
        if(TD(now, q->sent_t) < Q_INFLIGHT_MS) return;
        if(!q->resent && !p->busy){ q->resent = 1; q->sent_t = now; if(o && o->play) o->play(o->u, q->sent_id, 0); return; }
        if(!q->resent) return;                           /* still busy: wait */
        q->sent_id = 0;                                  /* resent once and it never came: the player wins */
    }
    if(q->expect_adv && q->cur >= 0){                    /* the song ended and the player has gone on by itself: if that is not our next song, ours plays instead */
        q_tgt t = target(q, 0);
        if(t.kind == 2 && q->sg[0] != p->id){ apply_target(q, t, now, o, 0); return; }
        if(t.kind == 1 && q->it[t.idx].id != p->id){ apply_target(q, t, now, o, 0); return; }
    }
    adopt(q, p->id, now, p->self, p->playing, o);
}

/* ---- the protective window ---------------------------------------------------------------------------------------- */
static int is_transport(int op){ return op == QC_GO || op == QC_PLAY || op == QC_NEXT || op == QC_PREV || op == QC_SG_PLAY || op == QC_PLAY_LIST; }
static int is_absolute(int op){ return op == QC_GO || op == QC_PLAY || op == QC_SG_PLAY || op == QC_PLAY_LIST; }
static int prot_uid(const q_t *q, uint32_t uid){
    int i = find_uid(q, uid), c = q->cur;
    return i >= 0 && c >= 0 && i >= c - 1 && i <= c + 1;
}
static int held(const q_t *q, const q_cmd *c){
    if(is_transport(c->op)) return q->zone == QZ_FREEZE;
    if(!q->edlock) return 0;
    switch(c->op){
    case QC_ADD: case QC_ADD_MANY: return !has_real_next(q);               /* with a real next it lands after cur+1; otherwise it would become the next song */
    case QC_ADD_NEXT: case QC_ADD_NEXT_MANY: case QC_CLEAR: case QC_REPEAT: case QC_SHUFFLE: case QC_AUTOPLAY: return 1;
    case QC_REMOVE: return prot_uid(q, c->uid);
    case QC_MOVE: { if(prot_uid(q, c->uid)) return 1; int a = find_uid(q, c->anchor); return a >= 0 && q->cur >= 0 && (a == q->cur - 1 || a == q->cur); }
    case QC_SG_QUEUE: { int a = c->anchor ? find_uid(q, c->anchor) : q->cur; if(a < 0) return !has_real_next(q); return q->cur >= 0 && (a == q->cur - 1 || a == q->cur); }
    case QC_SG_DISMISS: return !has_real_next(q) && q->sgn > 0 && q->sg[0] == c->arg;
    }
    return 0;
}

int q_submit(q_t *q, q_cmd c, uint32_t now){
    c.t = now;
    if(is_absolute(c.op)){                               /* the newest "play this" wins: older transport requests no longer mean anything */
        int w = 0; for(int i = 0; i < q->ncmd; i++) if(!is_transport(q->cmd[i].op)) q->cmd[w++] = q->cmd[i];
        q->ncmd = w;
    } else if(c.op == QC_NEXT || c.op == QC_PREV){
        int run = 0; for(int i = q->ncmd - 1; i >= 0 && q->cmd[i].op == c.op; i--) run++;
        if(run >= Q_NEXT_STACK) return 0;
    }
    if(q->ncmd >= Q_CMD_MAX) return 0;
    q->cmd[q->ncmd++] = c; return 1;
}

int q_submit_many(q_t *q, int op, const int *ids, int n, uint32_t now){
    if(n <= 0) return 0;
    if(!q->ncmd) q->npool = 0;
    if(q->npool + n > Q_POOL) return 0;
    int off = q->npool;
    q_cmd c = { op, 0, (uint32_t)off, n, 0 };
    q->npool += n; memcpy(q->pool + off, ids, n * sizeof ids[0]);
    if(!q_submit(q, c, now)){ q->npool = off; return 0; }
    return 1;
}

static void shuffle_tail(q_t *q, int on){
    int a = q->cur + 1, m = q->n - a; if(m < 2) return;
    if(on){ for(int i = q->n - 1; i > a; i--){ int j = a + (int)(rnd(q) % (uint32_t)(i - a + 1)); q_item t = q->it[i]; q->it[i] = q->it[j]; q->it[j] = t; } }
    else { for(int i = a + 1; i < q->n; i++){ q_item t = q->it[i]; int j = i - 1; while(j >= a && q->it[j].uid > t.uid){ q->it[j + 1] = q->it[j]; j--; } q->it[j + 1] = t; } }   /* insertion order restores the original order */
    q->gen++;
}

static void run(q_t *q, const q_cmd *c, uint32_t now, const q_out *o){
    uint32_t cu = q_cur_uid(q);
    switch(c->op){
    case QC_GO: { int i = find_uid(q, c->uid); if(i >= 0){ ev(o, SE_PLAY, q->it[i].id); go(q, i, now, o, 0); } break; }
    case QC_PLAY: {
        int best = -1;
        for(int i = q->cur + 1; i < q->n && best < 0; i++) if(q->it[i].id == c->arg) best = i;
        for(int i = q->cur; i >= 0 && best < 0; i--) if(q->it[i].id == c->arg) best = i;
        if(best < 0) best = ins(q, q->cur < 0 ? q->n : q->cur + 1, c->arg);
        if(best >= 0){ ev(o, SE_PLAY, q->it[best].id); go(q, best, now, o, 0); if(c->anchor) q->foreign = 1; }
        break; }
    case QC_NEXT: if(q->cur >= 0 && (q->pct < 0 || q->pct < Q_SKIP_PCT)) ev(o, SE_SKIP, q->it[q->cur].id); apply_target(q, target(q, 1), now, o, 1); break;
    case QC_PREV: if(q->cur > 0) go(q, q->cur - 1, now, o, 0); else if(q->cur == 0){ if(q->foreign && q->autoplay && o && o->fw) o->fw(o->u, -1); else go(q, 0, now, o, 0); } break;
    case QC_ADD: { int i = ins(q, q->n, c->arg); if(i >= 0 && q->cur < 0) go(q, i, now, o, 0); break; }
    case QC_ADD_NEXT: { int i = ins(q, q->cur < 0 ? q->n : q->cur + 1, c->arg); if(i >= 0 && q->cur < 0) go(q, i, now, o, 0); break; }
    case QC_ADD_MANY: { int first = -1; for(int k = 0; k < c->arg; k++){ int i = ins(q, q->n, q->pool[c->anchor + k]); if(first < 0) first = i; } if(first >= 0 && q->cur < 0) go(q, first, now, o, 0); break; }
    case QC_ADD_NEXT_MANY: { int at = q->cur < 0 ? q->n : q->cur + 1, first = -1; for(int k = 0; k < c->arg; k++){ int i = ins(q, at, q->pool[c->anchor + k]); if(i < 0) break; if(first < 0) first = i; at = i + 1; } if(first >= 0 && q->cur < 0) go(q, first, now, o, 0); break; }
    case QC_PLAY_LIST: {                                   /* play the list from its top; the rest of it replaces what was up next (what already played stays) */
        if(q->cur >= 0 && q->n > q->cur + 1){ q->n = q->cur + 1; q->gen++; }
        int at = q->cur < 0 ? q->n : q->cur + 1, first = -1;
        for(int k = 0; k < c->arg; k++){ int i = ins(q, at, q->pool[c->anchor + k]); if(i < 0) break; if(first < 0) first = i; at = i + 1; }
        if(first >= 0) go(q, first, now, o, 0);
        break; }
    case QC_REMOVE: {
        int i = find_uid(q, c->uid); if(i < 0) break;
        if(q->cur < 0 || i >= q->cur) ev(o, SE_REMOVE, q->it[i].id);   /* what is playing or still to come: a rejection; a song already played is only tidied away */
        if(i == q->cur){
            q_tgt t = target(q, 1); uint32_t tu = t.kind == 1 ? q->it[t.idx].uid : 0;
            if(t.kind == 2){ int k = promote(q); tu = k >= 0 ? q->it[k].uid : 0; }
            i = find_uid(q, c->uid); del(q, i); q->cur = -1;
            int ti = find_uid(q, tu);
            if(ti >= 0) go(q, ti, now, o, 0); else { q->expect_adv = 0; if(o && o->stop) o->stop(o->u); }
        } else del(q, i);
        break; }
    case QC_MOVE: {
        int i = find_uid(q, c->uid); if(i < 0 || c->uid == c->anchor) break;
        int cu_i = q->cur;
        q_item m = q->it[i]; memmove(q->it + i, q->it + i + 1, (q->n - i - 1) * sizeof q->it[0]); q->n--;
        int a = c->anchor ? find_uid(q, c->anchor) : -1; int at = c->anchor ? (a < 0 ? q->n : a + 1) : 0;
        memmove(q->it + at + 1, q->it + at, (q->n - at) * sizeof q->it[0]); q->it[at] = m; q->n++;
        fix_cur(q, cu); q->gen++;
        if(q->cur >= 0 && i > cu_i && find_uid(q, c->uid) < q->cur) ev(o, SE_MOVEUP, m.id);   /* an up-next song sent above the playing one */
        break; }
    case QC_CLEAR: {                                       /* arg 0: everything but the playing song goes; arg 1: only what is up next */
        if(c->arg == 1){ q->n = cu ? q->cur + 1 : 0; if(!cu) q->cur = -1; }
        else if(cu){ q_item k = q->it[q->cur]; q->it[0] = k; q->n = 1; q->cur = 0; } else { q->n = 0; q->cur = -1; }
        q->prepped_for = 0; q->gen++; break; }
    case QC_REPEAT: q->repeat = c->arg < 0 || c->arg > QR_ONE ? 0 : c->arg; q->prepped_for = 0; q->gen++; break;
    case QC_SHUFFLE: q->shuffle = c->arg != 0; shuffle_tail(q, q->shuffle); q->prepped_for = 0; break;
    case QC_AUTOPLAY: q->autoplay = c->arg != 0; q->prepped_for = 0; q->gen++; break;
    case QC_SG_PLAY: {
        int k = sg_find(q, c->arg); if(k < 0) break;
        sg_del(q, k); int i = ins(q, q->cur < 0 ? q->n : q->cur + 1, c->arg); if(i >= 0){ ev(o, SE_PLAY, c->arg); go(q, i, now, o, 0); }
        break; }
    case QC_SG_QUEUE: {
        int k = sg_find(q, c->arg); if(k < 0) break;
        sg_del(q, k);
        int at; if(c->anchor){ int a = find_uid(q, c->anchor); at = a >= 0 ? a + 1 : q->n; } else at = q->cur < 0 ? q->n : q->cur + 1;
        ins(q, at, c->arg); q->prepped_for = 0; break; }
    case QC_SG_DISMISS: { int k = sg_find(q, c->arg); if(k >= 0){ ev(o, SE_REMOVE, c->arg); sg_del(q, k); q->gen++; q->prepped_for = 0; } break; }
    }
}

void q_set_suggestions(q_t *q, const int *ids, int n){
    int keep = (q->edlock && !has_real_next(q) && q->sgn > 0) ? q->sg[0] : 0;     /* the ghost is locked while the window is up */
    int m = 0, out[Q_SG_MAX];
    if(keep) out[m++] = keep;
    for(int i = 0; i < n && m < Q_SG_MAX; i++){
        int dup = 0; for(int j = 0; j < m; j++) if(out[j] == ids[i]) dup = 1;
        for(int j = 0; j < q->n && !dup; j++) if(q->it[j].id == ids[i]) dup = 1;
        if(!dup) out[m++] = ids[i];
    }
    if(m == q->sgn && !memcmp(out, q->sg, m * sizeof out[0])) return;
    memcpy(q->sg, out, m * sizeof out[0]); q->sgn = m; q->gen++;
}

void q_tick(q_t *q, const q_player *p, uint32_t now, const q_out *o){
    reconcile(q, p, now, o);

    q->pct = p->have && p->dur_ms > 0 ? (int)(p->pos_ms * 100 / p->dur_ms) : -1;
    int active = p->have && p->playing && !p->scrubbing && p->dur_ms > 0 && q->cur >= 0;
    long rem = p->have && p->dur_ms > 0 ? p->dur_ms - p->pos_ms : 1L << 30;
    int zone = QZ_OPEN, end_fr = 0;
    if(active && rem <= Q_FREEZE_BEFORE_MS){ zone = QZ_FREEZE; end_fr = 1; }
    else if(active && rem <= Q_PREP_MS) zone = QZ_PREP;
    if(q->sw_valid && TD(now, q->switch_t) < Q_FREEZE_AFTER_MS) zone = QZ_FREEZE;
    q->edlock = zone != QZ_OPEN;
    if(p->busy || q->sent_id) zone = QZ_FREEZE;
    q->zone = zone;

    int ending = active && rem <= Q_END_MS;              /* the end is near enough that the player may move on by itself (it does so ~3 s early) */
    if(ending && !q->expect_adv){                        /* line up what plays next, for real */
        q->expect_adv = 1;
        if(!has_real_next(q) && q->repeat == QR_OFF && q->autoplay && q->sgn > 0) promote(q);
    } else if(p->have && p->dur_ms > 0 && rem > Q_END_MS + 200) q->expect_adv = 0;   /* seeked away from the end */

    if(zone >= QZ_PREP && q->prepped_for != q_cur_uid(q)){   /* tell the player side what is coming so it can warm it */
        q_tgt t = target(q, 0); int id = t.kind == 1 ? q->it[t.idx].id : t.kind == 2 ? q->sg[0] : 0;
        q->prepped_for = q_cur_uid(q);
        if(id > 0 && o && o->prep) o->prep(o->u, id);
    }

    if(q->expect_adv && !p->have && !q->sent_id && !p->busy) apply_target(q, target(q, 0), now, o, 0);   /* the song ended */

    /* the command list, in order. A command that cannot run yet stays; so does anything that touches a row a held command touches. */
    uint32_t hu[Q_CMD_MAX]; int nh = 0, w = 0;
    for(int i = 0; i < q->ncmd; i++){
        q_cmd c = q->cmd[i];
        if(is_transport(c.op) && TD(now, c.t) > Q_STALE_MS){ q->n_drop++; continue; }       /* stale: dropped */
        int dep = 0; for(int k = 0; k < nh; k++) if(c.uid && hu[k] == c.uid) dep = 1;
        int transport_held = 0; for(int k = 0; k < w; k++) if(is_transport(q->cmd[k].op)) transport_held = 1;
        if(dep || held(q, &c) || (is_transport(c.op) && transport_held)){
            if(c.uid && nh < Q_CMD_MAX) hu[nh++] = c.uid;
            q->cmd[w++] = c; continue; }
        run(q, &c, now, o);
        if(q->sent_id){ zone = QZ_FREEZE; q->zone = zone; }             /* a play just went out: nothing else moves the cursor until it lands */
    }
    q->ncmd = w; if(!w) q->npool = 0;
}

void q_load(q_t *q, const int *ids, int n, int cur, int repeat, int shuffle){
    q->n = 0; if(n > Q_MAX) n = Q_MAX;
    for(int i = 0; i < n; i++){ if(ids[i] <= 0) continue; q->it[q->n].uid = q->next_uid++; q->it[q->n].id = ids[i]; q->n++; }
    q->cur = cur >= 0 && cur < q->n ? cur : (q->n > 0 && cur >= q->n ? q->n - 1 : -1);
    q->repeat = repeat < 0 || repeat > QR_ONE ? 0 : repeat; q->shuffle = shuffle != 0;
    q->foreign = 0; q->sent_id = 0; q->resent = 0; q->expect_adv = 0; q->sw_valid = 0; q->prepped_for = 0; q->ncmd = 0; q->npool = 0;
    q->gen++;
}
