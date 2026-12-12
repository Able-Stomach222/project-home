/* SPDX-License-Identifier: GPL-3.0-or-later */
/* ui2_tx_hw: binds the transport (ui2_tx.c) to the real player. THIS FILE IS THE ONLY PLACE IN ui2 THAT MAY SEND THE PLAYER A COMMAND. */
#ifndef UI2_TX_HW_H
#define UI2_TX_HW_H
#include "ui2_tx.h"

/* the window: the adapter says which songs follow `id` in the queue (reads only); returns how many ids it wrote (0 = no window: a single song) */
typedef int (*tx_window_fn)(void *u, int id, int *ids, int cap);
void tx_hw_init(tx_t *t, tx_window_fn win, void *wu);
void tx_hw_obs(tx_obs *o, int want_id, int unlanded);   /* reads what the player and the audio device are doing */
#endif
