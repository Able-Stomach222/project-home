/* SPDX-License-Identifier: GPL-3.0-or-later */
/* ui2_nowrite.h: include this LAST in every ui2 file that is not ui2_tx_hw.c.
 * Nothing in ui2 may send the player a command except the transport (ui2_tx.c, bound to the firmware in ui2_tx_hw.c). A screen
 * asks the queue brain (q_submit) for a song, or the transport (tx_pause, tx_seek, tx_route) for the rest. These names are
 * poisoned: using one anywhere else is a compile error, so a new code path cannot talk to the player by the side door. */
#ifndef UI2_NOWRITE_H
#define UI2_NOWRITE_H
#pragma GCC poison ui_play_song_id ui_play_song_handover ui_play_window ui_seek_to ui_transport_command ui_recover_local
#pragma GCC poison modes_pick send_play_mode ipc_send_cmd ipc_send_automatic ui_probe_alias_play ui_play_list_ex ui_queue_jump
#endif
