/* SPDX-License-Identifier: GPL-3.0-or-later */
/* ui2_tx: the transport. The ONE writer to the player.
 *
 * Pure logic - no LVGL, no firmware calls, no clock of its own. Everything it does to the outside goes through tx_io
 * (ui2_tx_hw.c binds that to the real player; the tests bind it to a fake one).
 *
 * WHO TALKS TO IT
 *   the brain (ui2_q.c) says WHICH song:  tx_play, tx_fw, tx_park
 *   the person says what to DO with it:    tx_pause, tx_seek, tx_route
 *   the adapter feeds what the player is doing (tx_obs) into tx_tick, once per pump.
 * Nothing else in ui2 may send the player anything: ui2_dev.c poisons every direct call at compile time.
 *
 * ONE RULE FOR ALL OF IT: nothing is sent while the player is in the middle of a change.
 *   A change begins when the player's song changes (its own advance, or ours) or when the output route is switched, and ends
 *   when the audio device is running again (the kernel's state, not a position report). A request that arrives meanwhile is
 *   kept (newest play wins; pause toggles are counted) and carried out once, on the first tick the player is quiet.
 *   If the audio never comes (TX_SILENT_MS) the change is called silent: the output set-up is redone (at most twice) and the
 *   song asked for again, unless the person paused it. */
#ifndef UI2_TX_H
#define UI2_TX_H
#include <stdint.h>

#define TX_GAP_MS 300          /* two plays are never sent closer than this */
#define TX_SETTLE_MS 400       /* audio running this long after a change = the change is over */
#define TX_SILENT_MS 4000      /* no audio this long after a change = silent */
#define TX_ROUTE_MS 800        /* after the output route reports idle, wait this long before sending again */
#define TX_RECOVER_GAP_MS 20000
#define TX_PATH 256

typedef struct {
    void *u;
    int  (*play)(void *u, int id, int handover);   /* start this song (the hardware side builds the window); 1 = sent */
    void (*pause_toggle)(void *u);
    void (*fw_step)(void *u, int dir);             /* the player's own next (+1) / previous (-1) */
    int  (*seek)(void *u, long ms);
    int  (*recover)(void *u);                      /* redo the local output set-up; < 0 = refused */
    void (*route)(void *u, int to);                /* 0 Local, 1 USB DAC */
    void (*dump)(void *u, const char *tag);        /* write the audio device state to the log */
    void (*log)(void *u, const char *msg);
} tx_io;

typedef struct {
    const char *path;                 /* the file the player reports ("" = none) */
    int pcm_run, pcm_paused;          /* the audio device */
    int route_busy;                   /* the output route is switching */
    int playing;                      /* the player's own play / pause state */
    int want_id;                      /* the song the brain expects to be playing now (0 = none) */
    int unlanded;                     /* the brain sent a song twice and the player still has not shown it */
} tx_obs;

enum { TXH_NONE, TXH_PLAY, TXH_FW };

typedef struct {
    const tx_io *io;
    int tr; uint32_t tr_t, run_t; char path[TX_PATH]; int recov;      /* tr: a change is in progress */
    int hk, hid, hho, hdir; uint32_t hold_t;                          /* the one held request */
    int pause_odd;                                                    /* pause toggles waiting for the change to end */
    int park_wait;                                                    /* "pause what the player started by itself" waiting */
    int paused;                                                       /* the person paused it */
    int route_hold; uint32_t route_t;
    int have_play; uint32_t last_play_t, last_rec_t;
    int last_run, last_pcm_paused;                                    /* from the last tick (seek needs them) */
    int last_id, last_ho;                                             /* the last play sent */
    unsigned n_play, n_replay, n_hold, n_pause, n_seek, n_fw;         /* counters: the adapter and the tests watch them */
} tx_t;

void tx_init(tx_t *t, const tx_io *io);
void tx_play(tx_t *t, int id, int handover, uint32_t now);     /* the brain: start this song */
void tx_fw(tx_t *t, int dir, uint32_t now);                    /* the brain: nothing queued, the player's own next / previous */
void tx_park(tx_t *t, int playing, uint32_t now);              /* the brain: the player went on by itself with Auto Play off: pause it */
void tx_pause(tx_t *t, int playing, uint32_t now);             /* the person: play / pause */
int  tx_seek(tx_t *t, long dur_ms, int pct, long *to, uint32_t now);
int  tx_seek_ms(tx_t *t, long dur_ms, long ms, long *to, uint32_t now);   /* the same, to an exact time */   /* the person: 1 = sent, 0 = refused (changing, or no audio) */
void tx_route(tx_t *t, int to, uint32_t now);                  /* the person: Local / USB DAC */
void tx_tick(tx_t *t, const tx_obs *o, uint32_t now);
int  tx_changing(const tx_t *t);                               /* a change or a route switch is in progress */
#endif
