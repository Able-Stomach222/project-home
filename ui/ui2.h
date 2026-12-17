/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 diskOS contributors */
#ifndef UI2_H
#define UI2_H
#include "lvgl/lvgl.h"
#include <stdint.h>

/* ui2: the redesigned screens, laid out 1:1 from the measured HTML prototype (500px design space x 0.72 = the 360px
 * panel). Pure presentation: data arrives through u2_data so the host simulator and the device feed the same widgets.
 * Art is a CSS-style gradient string ("linear-gradient(135deg,#c31432,#240b36)" / "radial-gradient(circle at 35% 30%,...)"). */
typedef struct { const char *title, *artist, *album; int dur_s; const char *g; int plays; int ai; float score; } u2_song;
typedef struct { const char *name, *artist, *g; int year, n_songs; const char *genre; int dur_s; } u2_album;   /* dur_s: the album's total length (0 = unknown) */
typedef struct { const char *name; int n_albums, n_songs; const char *g; const char *banner; } u2_artist;   /* banner: a wide picture file from the artist's folder, or NULL */
typedef struct { int is_album; int idx; } u2_dial;   /* a Songs-tab tile: a song, or a whole album (badged) */
typedef struct {
    const u2_album *albums;  int n_albums;
    const u2_artist *artists; int n_artists;
    const u2_song *songs;    int n_songs;       /* songs[] doubles as the queue order */
    const u2_dial *dial;     int n_dial;
    int now;                 /* index into songs, -1 = nothing playing */
    int q_from, q_n;         /* the play queue = songs[q_from .. q_from+q_n) */
    int playing, pos_s;      /* transport */
    int hour, min, batt;     /* island */
    const char *const *genres; const int *genre_counts; int n_genres;
    int ov_from, ov_n;       /* the song slots beyond the library cache that the queue screen may also use (songs[ov_from .. ov_from+ov_n)) */
    int now_col_ser;         /* bumps when the playing cover's own colours replace the stand-in (same track, new colours) */
    int now_ser;             /* bumps whenever the playing track changes (the 'now' slot is reused, so the index alone cannot tell) */
    int charging;            /* on the charger: the island battery shows a bolt (last field, so the positional initialisers stay valid) */
} u2_data;

typedef struct {
    void (*menu)(int idx);        /* -1 the menu itself; 0 Music 1 Home 2 Now Playing 3 USB DAC 4 Themes 5 Search 6 Apps 7 Settings */
    void (*open_album)(int i);  void (*open_artist)(int i);  void (*play_song)(int i);
    void (*toggle)(void); void (*prev)(void); void (*next)(void);
    void (*open_np)(void);
    void (*seek_pct)(int pct);
    void (*queue)(void);
    void (*back)(void);
    void (*debug)(void);          /* long-press on the menu's top edge: the screen launcher */
    void (*qprep)(void);          /* (re)read the player's queue into songs[q_from .. q_from+q_n); row 0 is the playing song */
    void (*qjump)(int row);       /* play queue row (0-based) */
    void (*open_genre)(int i);    /* a tap on a genre in the Genres wheel */
    int  (*genre_songs)(int g, int *out, int cap);   /* indices into songs[] of genre g */
    int  (*usb_state)(void);      /* 1 = the USB DAC source is active */
    void (*usb_toggle)(void);     /* switch USB DAC on / back to local playback */
    void (*usb_modes)(void);      /* the full source picker (stock) */
    void (*qadd)(int song);       /* add songs[song] to ui2's Up Next (plays it at once when nothing is playing) */
    void (*qadd_album)(int album);/* add every song of the album, in order */
    int  (*uq_n)(void);           /* Up Next length */
    int  (*uq_get)(int k);        /* Up Next k -> index into songs[], -1 if unavailable */
    void (*uq_remove)(int k);
    void (*uq_move)(int k, int to);
    void (*uq_play)(int k);       /* play Up Next k now (it leaves the list) */
    void (*qnext)(int song);      /* put songs[song] first in Up Next (plays right after the current song) */
    void (*qnext_album)(int album);
    void (*play_album)(int album, int shuffle);   /* play the album from the top (or shuffled); the rest becomes Up Next */
    int (*uh_n)(void); int (*uh_get)(int k); void (*uh_play)(int k);  void (*ql_move)(int k, int to); void (*ql_tap)(int k); void (*ql_remove)(int k); void (*ql_copy_next)(int k);
    int (*ap_on)(void); void (*ap_set)(int on); int (*ap_mode)(void); int (*ap_set_mode)(int m); int (*ua_n)(void); int (*ua_get)(int k); int (*au_song)(int si); int (*ua_act)(int k, int op, int pos); int (*ua_play)(int si);   /* a tap on a suggestion (by song index): it plays now, the song it replaces is filed; safe against a stale row */   /* ua_act: op 0 = dismiss suggestion k, 1 = put it into Up Next at pos (-1 = first); returns 1 when done */   /* autoplay: on/off, mode (0 auto, 1 random, 2 artist; set_mode returns the songs it lined up), the suggestion list (indices into songs[]), whether a song came from autoplay */   /* ql_tap: make the row at k (played, playing, up next) the playing song */   /* reorder the whole list shown (played, playing, up next); the playing song keeps playing wherever it ends up */   /* songs that already played (oldest first): the queue keeps them above the playing one */
    void (*ql_clear)(int next_only);   /* clear the queue: everything but the playing song (0), or only what is up next (1) */
    uint32_t (*q_uid)(int kind, int k);   /* the brain's row id: kind 0 played k, 1 the playing row, 2 up next k (0 = none) */
    void (*seek_ms)(long ms);   /* jump to an exact time in the playing song (a tapped lyric line) */
} u2_act;
void u2_set_data(const u2_data *d);
void u2_set_actions(const u2_act *a);
void u2_hub_set_tab(int tab);
int u2_hub_songs(void);   /* the Songs page (opened from the main menu) is showing */
int u2_hub_tab(void);
void u2_hub_reset(void);
void u2_chrome_sync(void);
int u2_saver(void);
void u2_toast_err_pub(int code, const char *msg);   /* a failure toast that ends with its code, E<nn> (codes: ui2.c, enum near u2_toast_err) */
int u2_autooff_secs(int stock);   /* the idle power-off timer, in seconds: the Auto shutdown choice, at most 30 s in battery saver */
int u2_hints_on(void); void u2_hints_set(int on); void u2_hint_mark(int h);   /* battery saver: 1 while the battery is low (<= 20%, until 25% or the charger) - features that cost power check this */
void u2_dark(int dark);   /* the panel is off (1) / on (0): ui2 stops and restarts its visual timers */
/* the queue is ui2's own overlay on the top layer (not a screen); main.c feeds it the raw touch while it is up */
void u2_queue_open(void); void u2_queue_open_instant(void); void u2_queue_close(void); void u2_queue_close_now(void); int u2_queue_active(void); int u2_scrubbing(void); void u2_queue_refresh(void);
void u2_queue_touch_begin(int sx, int sy); void u2_queue_touch_move(int dy, int adx, int ady, int dx); void u2_queue_touch_end(int dy, int dt);   /* the track changed: refresh the mini player and the island's art in place */
void u2_hub_refresh(void);
int u2_theme_ready(void);
uint32_t u2_theme_fp(void);
void u2_theme_tick(void);
void u2_theme_snap(void);
int u2_theme_page(int kind);
void u2_retheme(int which);
void u2_now_refresh(void);
void u2_now_lyrics_tick(void);   /* the Now Playing lyrics island follows the song (4 times a second) */
void u2_menu_refresh(void);
const lv_font_t *u2_font_px(int px, int w);   /* the theme's font (or the stock face) at a size in panel pixels, for screens outside ui2.c */
void u2_menu_home(int from_now);
void u2_menu_leave(void);
void u2_menu_test_rev(void);
void u2_menu_create(lv_obj_t *root);
void u2_genres_create(lv_obj_t *root);
void u2_genre_create(lv_obj_t *root, int genre);
void u2_alist_create(lv_obj_t *root, int artist, int kind);   /* kind 0 = the artist's songs, best first; 1 = their albums */
void u2_usb_create(lv_obj_t *root);
void u2_usb_refresh(void);
void u2_set_create(lv_obj_t *root); void u2_set_refresh(void);   /* SCR_U2SET: our Settings page (diskOS settings, SSH, Battery, Power off, Restart) */
void u2_themes_create(lv_obj_t *root);   /* SCR_U2THEMES: pick a theme folder from the card (5 s keep-or-revert) */
void u2_themes_refresh(void);
void u2_icons_use(const char *dir);   /* a theme's icon folder (<dir>/<name>_<px>.a8, same size as the built-in); NULL = the built-in set */
void u2_icons_retry(void);   /* forget the "no such piece" answers and half-read atlas: look again (the card was not ready when the theme was set) */
void u2_hub_create(lv_obj_t *root, int tab);        /* 0 albums, 1 artists, 2 genres, 3 songs (no tab row) */
void u2_now_create(lv_obj_t *root);
void u2_queue_create(lv_obj_t *root);
void u2_now_set_hi(const lv_image_dsc_t *d);
void u2_now_pull_cancel(void);
void u2_album_create(lv_obj_t *root, int album);
void u2_artist_create(lv_obj_t *root, int artist);
int u2_artist_open_idx(void);
lv_obj_t *u2_island(lv_obj_t *parent, int with_np);
lv_obj_t *u2_mini(lv_obj_t *parent);
void u2_clock_refresh(void);   /* every time label on screen takes DATA's clock (the adapter updates it each minute) */
lv_obj_t *u2_lock_create(lv_obj_t *root);
int u2_lock_stale(void);   /* the song or play state changed since the lock screen was built */
lv_obj_t *u2_lock_hint(lv_obj_t *parent);
void u2_mouse_nav(void);   /* a navigation took this finger: no other interaction may claim it until it lifts */
void u2_lock_hint_show(void);     /* fade the hint in (a tap on the lock screen) */
void u2_lock_hint_drag(int dy);   /* the hint rides a swipe-up finger (dy<0); 0 resets */   /* the image lock screen's one hint line (inverting, with a shadow) */
void u2_lock_tick(void);   /* moves the progress arc */   /* the lock screen, style Now Playing */
#endif
