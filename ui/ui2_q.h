/* SPDX-License-Identifier: GPL-3.0-or-later */
/* ui2_q: the queue brain. Pure logic - no LVGL, no player calls, no clock of its own.
 *
 * One list (q_item it[], cursor cur): everything before cur is played, cur is playing, everything after is up next.
 * Auto Play suggestions are a separate list; sg[0] is the "ghost" next song: it counts as the next song for prep and for
 * what happens at the end, but it is not in it[] until the brain promotes it at the start of the end-of-song window.
 *
 * ONE WRITER: only q_tick / q_submit change the model. Every screen, button and gesture calls q_submit(command) and
 * returns at once; the brain works the command list one command at a time, in order. Commands name songs by uid (stable
 * row key), never by index, so a command queued behind another never points at the wrong row.
 *
 * PROTECTIVE WINDOW (from the player's remaining time, never from timers or flags):
 *   QZ_PREP    ~2 s .. 0.5 s before the end   cur-1, cur, cur+1 and the gaps between them are locked
 *   QZ_FREEZE  0.5 s before the end .. 0.5 s after the switch (and while a play is in flight)
 *                                              same lock, and the cursor is frozen: transport commands wait
 * A held command is not lost: it stays in the list and runs on the first tick the zone allows it.
 * Pause, seek and scrubbing freeze the window (no end is approaching). */
#ifndef UI2_Q_H
#define UI2_Q_H
#include <stdint.h>

#define Q_MAX 256
#define Q_SG_MAX 15
#define Q_CMD_MAX 32
#define Q_PREP_MS 2000
#define Q_FREEZE_BEFORE_MS 500
#define Q_FREEZE_AFTER_MS 500
#define Q_END_MS 3800          /* the song counts as ending this long before its reported end: the player starts its own next song ~3 s early (seen on the Disc), and that must be read as the end, not as a song someone queued */
#define Q_STALE_MS 2000        /* a transport command that waited longer than this is dropped */
#define Q_NEXT_STACK 3         /* Next / Prev presses that may wait at once */
#define Q_POOL 512             /* song ids carried by bulk commands (an album) while they wait */
#define Q_SKIP_PCT 80          /* a Next press before this much of the song has played is a skip (a point down); after it, the song was heard */
#define Q_INFLIGHT_MS 3000     /* a play the player has not shown yet: wait this long, resend once, then adopt the player */

enum { QR_OFF, QR_ALL, QR_ONE };
enum { QZ_OPEN, QZ_PREP, QZ_FREEZE };
enum { QC_NONE, QC_GO, QC_PLAY, QC_NEXT, QC_PREV, QC_ADD, QC_ADD_NEXT, QC_REMOVE, QC_MOVE, QC_CLEAR,
       QC_REPEAT, QC_SHUFFLE, QC_AUTOPLAY, QC_SG_PLAY, QC_SG_DISMISS,
       QC_ADD_MANY, QC_ADD_NEXT_MANY, QC_PLAY_LIST, QC_SG_QUEUE };   /* the MANY ops carry their ids in the pool (anchor = offset, arg = count) */

typedef struct { uint32_t uid; int id; } q_item;
/* uid: the row (GO, REMOVE, MOVE); anchor: MOVE puts uid after this row (0 = top), SG_QUEUE does the same for the suggestion in arg (0 = right after the playing song), PLAY with anchor 1 means "the player's own list carries on after this"; arg: a song id (PLAY, ADD, ADD_NEXT, SG_*) or a value (REPEAT, SHUFFLE, AUTOPLAY) */
typedef struct { int op; uint32_t uid, anchor; int arg; uint32_t t; } q_cmd;
/* what the player says right now. have: a track is loaded; id: its song id (0 = unknown); busy: a play is still being set up */
typedef struct { int have, id, playing, scrubbing, busy; long pos_ms, dur_ms; int self; } q_player;   /* self: the player moved on by itself (nobody asked for this song) */
/* play: start a song (handover = it follows a song that just ended); prep: this song is next, warm it; stop: the queue is over; fw: no queue left, let the player's own next / previous (dir +1 / -1) act */
enum { SE_PLAY, SE_SKIP, SE_REMOVE, SE_MOVEUP };   /* what the person's own choice says about a song: tapped to play / skipped early / deleted or dismissed / moved above the playing song */
typedef struct { void *u; void (*play)(void *u, int id, int handover); void (*prep)(void *u, int id); void (*stop)(void *u); void (*fw)(void *u, int dir); void (*park)(void *u); void (*score)(void *u, int ev, int id); } q_out;   /* park: the player went on to a song nobody queued while Auto Play is off: hold it, do not queue it */

typedef struct {
    q_item it[Q_MAX]; int n, cur;                 /* cur = -1 when nothing is queued */
    int sg[Q_SG_MAX], sgn;
    int repeat, shuffle, autoplay;
    unsigned n_end; int parked_id;                /* Next pressed at the end of the queue with nothing to play (a log / toast hook); the song parked instead of queued */
    unsigned n_drop;                              /* transport commands that waited too long and were thrown away (a log hook) */
    int foreign;                                  /* the player started the current song itself (stock screen, hardware): when the queue runs out, its own order carries on */
    int pool[Q_POOL], npool;
    q_cmd cmd[Q_CMD_MAX]; int ncmd;
    uint32_t gen;                                 /* bumps on every change: listeners redraw when it moves */
    int zone;                                     /* the zone of the last tick */
    int pct;                                      /* how far into the playing song the last tick was, 0..100 (-1 = unknown) */
    int edlock;                                   /* edits to the locked rows wait: the end window or the first half second after a switch (not while a play is merely in flight) */
    /* internals */
    uint32_t next_uid, rng, switch_t, prepped_for, sent_t; int sw_valid, sent_id, resent, expect_adv;
} q_t;

void q_init(q_t *q);
int  q_submit(q_t *q, q_cmd c, uint32_t now);
int  q_submit_many(q_t *q, int op, const int *ids, int n, uint32_t now);     /* 1 accepted, 0 refused (list full / too many Next presses) */
void q_tick(q_t *q, const q_player *p, uint32_t now, const q_out *o);
void q_set_suggestions(q_t *q, const int *ids, int n);
int  q_next_id(const q_t *q);                     /* the song that plays after this one (real next, else the ghost), 0 = none */
int  q_role(const q_t *q, int i);                 /* -1 played, 0 playing, 1 up next */
uint32_t q_cur_uid(const q_t *q);
void q_load(q_t *q, const int *ids, int n, int cur, int repeat, int shuffle);   /* replace the list with a saved one (nothing is played); cur = -1 when none was playing */
#endif
