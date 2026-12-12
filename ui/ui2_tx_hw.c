/* SPDX-License-Identifier: GPL-3.0-or-later */
/* ui2_tx_hw: the real player behind the transport. The only ui2 file that sends it anything. */
#include <stdio.h>
#include <string.h>
#include "ui2_tx_hw.h"
#include "screens.h"
#include "ipc.h"

extern int ui_play_song_id(int id);
extern int ui_play_song_handover(int id);   /* a switch made while a track is already running (no local-output re-init) */
extern int ui_play_window(const int *ids, int n, int handover);
extern int ui_seek_to(long ms);
extern int ui_recover_local(void);
extern void ui_pcm_dump(const char *tag);
extern int ui_local_pcm_running(void);
extern int ui_local_pcm_paused(void);
extern int modes_output_busy(void);

#define HW_WIN 12
static struct { tx_window_fn win; void *wu; } H;

static int hw_play(void *u, int id, int ho){
    (void)u; int ids[HW_WIN], n = H.win ? H.win(H.wu, id, ids, HW_WIN) : 0, m = 0;
    if(n > 0){
        m = ui_play_window(ids, n, ho);
        fprintf(stderr, "u2window id=%d: %d rows given to the player (%d asked)%s\n", id, m, n, m > 0 ? "" : " - not possible, played the old way"); fflush(stderr);
    }
    if(m <= 0){ if(ho) ui_play_song_handover(id); else ui_play_song_id(id); }
    return 1;
}
static void hw_pause(void *u){ (void)u; ui_transport_command("0201000C0000"); }
static void hw_fw(void *u, int dir){ (void)u; fprintf(stderr, "u2fw %s (queue has nothing: player's own order)\n", dir > 0 ? "next" : "prev"); fflush(stderr); ui_transport_command(dir > 0 ? "0201000C0001" : "0201000C0002"); }
static int hw_seek(void *u, long ms){ (void)u; return ui_seek_to(ms); }
static int hw_recover(void *u){ (void)u; return ui_recover_local(); }
static void hw_route(void *u, int to){ (void)u; modes_pick(to); }
static void hw_dump(void *u, const char *tag){ (void)u; ui_pcm_dump(tag); }
static void hw_log(void *u, const char *m){ (void)u; fprintf(stderr, "%s\n", m); fflush(stderr); }

static const tx_io HW_IO = { NULL, hw_play, hw_pause, hw_fw, hw_seek, hw_recover, hw_route, hw_dump, hw_log };

void tx_hw_init(tx_t *t, tx_window_fn win, void *wu){ H.win = win; H.wu = wu; tx_init(t, &HW_IO); }

void tx_hw_obs(tx_obs *o, int want_id, int unlanded){
    static track_state_t st;
    memset(o, 0, sizeof *o); ipc_get_state(&st);
    o->path = st.path; o->pcm_run = ui_local_pcm_running(); o->pcm_paused = ui_local_pcm_paused();
    o->route_busy = modes_output_busy(); o->playing = ui_view_playing() && !o->pcm_paused;
    o->want_id = want_id; o->unlanded = unlanded;
}
