/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 diskOS contributors */
#include "screens.h"
#include "theme.h"
#include "theme_kit.h"
#include "ipc.h"
#include "i18n.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

/* Wheel menu Home (prototype: Music / Genres / Now Playing / USB DAC / Settings, centred item large, others fade),
 * with a clock island on top. It is an opaque layer over the stock Home widgets, which keep running unseen
 * underneath (status polling, weather and the theme kits are untouched). */
#define WH_N     5
#define WH_ITEM  64
static const struct { const char *name; int scr; } WH[WH_N] = {
    { "Library", SCR_LIBRARY }, { "Genres", SCR_LIBRARY }, { "Now Playing", SCR_NOWPLAYING },
    { "USB DAC", SCR_WORKMODE }, { "Settings", SCR_SETTINGS } };
static lv_obj_t *g_panel, *g_wheel, *g_island, *g_clock, *g_item[WH_N];

static void wh_style(void){
    lv_coord_t cy = lv_obj_get_scroll_y(g_wheel) + 180 - 0;   /* wheel spans the screen: its centre in content space */
    for(int i = 0; i < WH_N; i++){
        lv_coord_t ic = 148 + i * WH_ITEM + WH_ITEM / 2;      /* pad_top 148 puts item 0's centre at screen centre at scroll 0 */
        int d = ic - cy; if(d < 0) d = -d;
        lv_obj_t *l = g_item[i];
        if(d < 32){ lv_obj_set_style_text_font(l, TF(UI_32), 0); lv_obj_set_style_text_opa(l, LV_OPA_COVER, 0); }
        else if(d < 100){ lv_obj_set_style_text_font(l, TF(UI_24), 0); lv_obj_set_style_text_opa(l, LV_OPA_50, 0); }
        else { lv_obj_set_style_text_font(l, TF(UI_20), 0); lv_obj_set_style_text_opa(l, LV_OPA_20, 0); }
    }
}
static void wh_scroll_cb(lv_event_t *e){ (void)e; wh_style(); }
static void wh_item_cb(lv_event_t *e){
    if(lv_event_get_code(e) != LV_EVENT_CLICKED) return;
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    lv_coord_t target = i * WH_ITEM;                          /* scroll position that centres item i */
    lv_coord_t cur = lv_obj_get_scroll_y(g_wheel);
    int off = (int)(cur - target); if(off < 0) off = -off;
    if(off > WH_ITEM / 2){ lv_obj_scroll_to_y(g_wheel, target, LV_ANIM_ON); return; }   /* first tap centres it */
    screen_show(WH[i].scr);
}
static void wh_island_np_cb(lv_event_t *e){ (void)e; screen_show(SCR_NOWPLAYING); }

static void wh_tick(lv_timer_t *t){
    (void)t;
    if(screen_current() != SCR_HOME) return;
    time_t now = time(NULL); struct tm tmv; localtime_r(&now, &tmv);
    char b[16]; snprintf(b, sizeof b, "%d:%02d", tmv.tm_hour % 12 ? tmv.tm_hour % 12 : 12, tmv.tm_min);
    if(strcmp(lv_label_get_text(g_clock), b)) lv_label_set_text(g_clock, b);
}

void homewheel_refresh(void){ if(g_panel){ ui_tint_root(g_panel); lv_obj_move_foreground(g_panel); wh_tick(NULL); } }

void homewheel_create(lv_obj_t *root){
    g_panel = lv_obj_create(root); lv_obj_remove_style_all(g_panel);
    lv_obj_set_size(g_panel, 360, 360); lv_obj_set_pos(g_panel, 0, 0);
    lv_obj_clear_flag(g_panel, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(g_panel, TC(CANVAS), 0); lv_obj_set_style_bg_opa(g_panel, LV_OPA_COVER, 0);

    g_wheel = lv_obj_create(g_panel); lv_obj_remove_style_all(g_wheel);
    lv_obj_set_size(g_wheel, 360, 360); lv_obj_set_pos(g_wheel, 0, 0);
    lv_obj_set_style_pad_top(g_wheel, 148, 0); lv_obj_set_style_pad_bottom(g_wheel, 148, 0);
    lv_obj_set_flex_flow(g_wheel, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(g_wheel, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(g_wheel, 0, 0);
    lv_obj_set_scroll_dir(g_wheel, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(g_wheel, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_scroll_snap_y(g_wheel, LV_SCROLL_SNAP_CENTER);
    lv_obj_add_flag(g_wheel, LV_OBJ_FLAG_SCROLL_MOMENTUM | LV_OBJ_FLAG_SCROLL_ONE);
    for(int i = 0; i < WH_N; i++){
        lv_obj_t *r = lv_obj_create(g_wheel); lv_obj_remove_style_all(r);
        lv_obj_set_size(r, 300, WH_ITEM);
        lv_obj_clear_flag(r, LV_OBJ_FLAG_SCROLLABLE); lv_obj_add_flag(r, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SNAPPABLE);
        ui_on(r, wh_item_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i, "home.wheel", UI_CORE);
        lv_obj_t *l = lv_label_create(r); lv_label_set_text(l, tr(WH[i].name));
        lv_obj_set_style_text_color(l, TC(TEXT_PRIMARY), 0);
        lv_obj_center(l);
        g_item[i] = l;
    }
    lv_obj_add_event_cb(g_wheel, wh_scroll_cb, LV_EVENT_SCROLL, NULL);

    g_island = lv_obj_create(g_panel); lv_obj_remove_style_all(g_island);
    lv_obj_set_size(g_island, 132, 32); lv_obj_set_pos(g_island, 114, 12);
    lv_obj_set_style_radius(g_island, 16, 0);
    lv_obj_set_style_bg_color(g_island, TC(SURFACE_RAISED), 0); lv_obj_set_style_bg_opa(g_island, LV_OPA_COVER, 0);
    lv_obj_clear_flag(g_island, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(g_island, LV_OBJ_FLAG_CLICKABLE);
    ui_on(g_island, wh_island_np_cb, LV_EVENT_CLICKED, NULL, "home.island", UI_CORE);
    g_clock = lv_label_create(g_island); lv_label_set_text(g_clock, "--:--");
    lv_obj_set_style_text_font(g_clock, TF(UI_16), 0); lv_obj_set_style_text_color(g_clock, TC(TEXT_PRIMARY), 0);
    lv_obj_center(g_clock);

    lv_obj_scroll_to_y(g_wheel, 2 * WH_ITEM, LV_ANIM_OFF);    /* starts on Now Playing, like the prototype */
    wh_style();
    lv_timer_create(wh_tick, 1000, NULL);
}
