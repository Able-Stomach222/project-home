/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 diskOS contributors */
#include "screens.h"
#include "theme.h"
#include "theme_kit.h"
#include "musicdb.h"
#include "ipc.h"
#include <stdio.h>
#include <string.h>

/* Mini player: a pill on lv_layer_top at the bottom of the music/list screens while a song is loaded.
 * Tap the pill -> Now Playing; tap the round button -> play/pause. Prototype: 270x58 at 500 -> 194x42 here. */
static lv_obj_t *g_mp, *g_dot, *g_title, *g_pp, *g_ppl;
static char g_last_path[256];
static int  g_last_play = -1;

static int mp_screen_ok(int s){
    switch(s){
        case SCR_LIBRARY: case SCR_PLVIEW: case SCR_FOLDER: case SCR_SEARCH: case SCR_PLPICK: return 1;
        default: return 0;
    }
}
static void mp_open_cb(lv_event_t *e){ (void)e; screen_show(SCR_NOWPLAYING); }
static void mp_pp_cb(lv_event_t *e){ (void)e; ui_transport_command("0201000C0000"); lv_obj_send_event(g_mp, LV_EVENT_REFRESH, NULL); }

static void mp_tick(lv_timer_t *t){
    (void)t;
    track_state_t st; ipc_get_state(&st);
    int show = st.have_track && st.path[0] && mp_screen_ok(screen_current()) && !kbinput_active();   /* never over the keyboard */
    if(!show){ if(!lv_obj_has_flag(g_mp, LV_OBJ_FLAG_HIDDEN)) lv_obj_add_flag(g_mp, LV_OBJ_FLAG_HIDDEN); return; }
    if(lv_obj_has_flag(g_mp, LV_OBJ_FLAG_HIDDEN)){ lv_obj_remove_flag(g_mp, LV_OBJ_FLAG_HIDDEN); g_last_path[0] = 0; g_last_play = -1; }
    lv_obj_move_foreground(g_mp);
    if(strcmp(g_last_path, st.path)){
        snprintf(g_last_path, sizeof g_last_path, "%s", st.path);
        const char *ti = ipc_display_title(&st);
        lv_label_set_text(g_title, ti && ti[0] ? ti : "Now Playing");
        int rgb = mdb_song_accent(st.path);
        lv_obj_set_style_bg_color(g_dot, rgb > 0 ? theme_color_from_rgb((uint32_t)rgb) : TC(ACCENT_PRIMARY), 0);
    }
    int pl = ui_view_playing();
    if(pl != g_last_play){ g_last_play = pl; ui_pp_glyph(g_ppl, pl); }
}

void miniplayer_init(void){
    if(g_mp) return;
    g_mp = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(g_mp);
    lv_obj_set_size(g_mp, 194, 42); lv_obj_set_pos(g_mp, 83, 288);
    lv_obj_set_style_radius(g_mp, 21, 0);
    lv_obj_set_style_bg_color(g_mp, TC(SURFACE_RAISED), 0);
    lv_obj_set_style_bg_opa(g_mp, LV_OPA_COVER, 0);
    lv_obj_clear_flag(g_mp, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(g_mp, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_HIDDEN);
    ui_on(g_mp, mp_open_cb, LV_EVENT_CLICKED, NULL, "mini.open", UI_CORE);

    g_dot = lv_obj_create(g_mp); lv_obj_remove_style_all(g_dot);
    lv_obj_set_size(g_dot, 30, 30); lv_obj_set_pos(g_dot, 6, 6);
    lv_obj_set_style_radius(g_dot, 15, 0); lv_obj_set_style_bg_opa(g_dot, LV_OPA_COVER, 0);
    lv_obj_clear_flag(g_dot, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);

    g_title = lv_label_create(g_mp);
    lv_label_set_long_mode(g_title, LV_LABEL_LONG_DOT);
    lv_obj_set_pos(g_title, 44, 10); lv_obj_set_size(g_title, 100, 22);
    lv_obj_set_style_text_font(g_title, TF(USER_16), 0);
    lv_obj_set_style_text_color(g_title, TC(TEXT_PRIMARY), 0);

    g_pp = lv_button_create(g_mp); lv_obj_remove_style_all(g_pp);
    lv_obj_set_size(g_pp, 34, 34); lv_obj_set_pos(g_pp, 154, 4);
    lv_obj_set_ext_click_area(g_pp, 4);
    lv_obj_set_style_radius(g_pp, 17, 0);
    lv_obj_set_style_bg_color(g_pp, TC(TEXT_PRIMARY), 0); lv_obj_set_style_bg_opa(g_pp, LV_OPA_COVER, 0);
    ui_on(g_pp, mp_pp_cb, LV_EVENT_CLICKED, NULL, "mini.pp", UI_CORE);
    g_ppl = lv_label_create(g_pp);
    lv_obj_set_style_text_color(g_ppl, TC(CANVAS), 0);
    lv_obj_center(g_ppl);

    lv_timer_create(mp_tick, 400, NULL);
}
