/* SPDX-License-Identifier: GPL-3.0-or-later */
/* ui2 themes: data only. A theme is a folder on the card, <card>/Themes/<id>/theme.json, parsed here into a small struct (no code, no scripts, strict size limits).
 * ui2.c is the one place a theme is applied (colour roles); this module only finds, reads, validates and remembers themes. */
#ifndef UI2_THEMES_H
#define UI2_THEMES_H
#include <stddef.h>
#include <stdint.h>

#ifndef U2T_DIR
#define U2T_DIR "/tmp/sdcard/Themes"          /* one folder per theme */
#endif
#ifndef U2T_CUR
#define U2T_CUR "/usr/data/ui2_theme.cur"     /* the kept theme: its id, then its json (so a theme works with no card) */
#endif
#define U2T_MAX 48                            /* themes listed */
#define U2T_FORMAT 3                          /* the newest theme format this player reads (3: magenta fill key, white/grey/black are literal; 2: render flag, per-screen backdrops; older themes load, their pictures drawn as drawn) */
#define U2T_FILE_MAX 4096                     /* bytes of theme.json read */

/* roles, in u2_roles order */
enum { U2T_BG, U2T_ROW, U2T_SURF, U2T_LINE, U2T_TEXT, U2T_MUTE, U2T_A1, U2T_A2, U2T_NROLE };

typedef struct {
    char id[48], name[40], author[32];
    int fixed;                                /* 1: the colours below are the colours; 0: adaptive (the cover picks them, the settings and any listed role shape the result) */
    uint8_t have[U2T_NROLE]; uint32_t c[U2T_NROLE];   /* roles the theme names (0xRRGGBB) */
    uint8_t has_base; uint32_t base;          /* adaptive: the dark the cover's tint is mixed into */
    uint8_t has_accent; uint32_t accent;      /* adaptive: one accent for both accent roles (made readable on the ground) */
    int ver;                                  /* format_version from theme.json (1 when absent) */
    uint8_t bad; char err[72];                /* scan: a folder whose theme.json was refused is still listed, with why */
    int crisp;                                /* render: crisp (nearest-neighbour pictures, no pulse scaling, whole-pixel text); 0 = smooth (default) */
    char font_name[32], font_license[48];     /* the theme's own letters (ui2_font): the face's name and its licence, as the artist wrote them */
    int16_t fbase[2], fgap[2], fspace[2]; uint8_t fcrisp;     /* [0] small sheet, [1] large: the row the letters stand on, the space between letters, the width of a space (-1 = the default) */
    int depth;                                /* adaptive: how strongly the cover tints the ground, percent (default 100, 0..200) */
} u2_theme_t;

int  u2t_parse(const char *txt, size_t n, u2_theme_t *t);   /* 0 ok; <0 invalid (reason in u2t_err) */
const char *u2t_err(void);
int  u2t_scan(u2_theme_t *out, int max);                    /* the cards's themes (valid ones), sorted by id; -1 no card, else the count */
int  u2t_load(const char *id, u2_theme_t *t);               /* by id, from the card; 0 ok */
int  u2t_preview_path(const char *id, char *out, size_t cap);   /* <card>/Themes/<id>/preview.jpg if it exists (0 ok); a square picture, JPEG (the player has no PNG decoder: the web builder converts) */
int  u2t_dir(const char *id, char *out, size_t cap);          /* <card>/Themes/<id> (0 ok); pictures in it: bg.u2i, mask_song.u2i, mask_album.u2i, mask_artist.u2i */
int  u2t_icons_dir(const char *id, char *out, size_t cap);   /* <card>/Themes/<id>/icons if the folder exists (0 ok) */
/* limits on what a theme folder may hold (checked before a theme is tried): */
#define U2T_ROOT_ENTRIES 24      /* files/folders directly in the theme folder */
#define U2T_ICON_ENTRIES 64      /* files in icons/ */
#define U2T_FILE_CAP (300 * 1024) /* any one file (a button drawn to 2.5x, clamped to the 360 px screen, is under 300 KB) */
#define U2T_BACKDROP_CAP (264 * 1024) /* bg.u2i and bg_<screen>.u2i: a 360x360 RGB565 picture is 253 KB */
#define U2T_ATLAS_CAP (416 * 1024) /* atlas.u2i only: one sheet up to 320x320 */
#define U2T_TOTAL_CAP (4608 * 1024)  /* all of it: a 360x360 backdrop on every screen plus every piece drawn out to 2.5x */
#define U2T_SCREENS "home menu now queue genres dial usb lock"   /* bg_<screen>.u2i names a theme may carry */
typedef struct { char nm[20]; int x, y, w, h, sl, a, b, bw; } u2t_atl_t;   /* sl 255 = a trimmed sprite drawn past its box (a, b = where its corner sits against the box); a nine-slice with a = overdraw margin; bw = a trimmed sprite's own box width (0 = any), so a picture made for one size is never shown at another */
#define U2T_TRIM 255
int  u2t_atlas_line(const char *ln, u2t_atl_t *e);          /* one atlas.txt line: 1 parsed, 0 blank, -1 malformed (the one parser, for the audit and the loader) */
int  u2t_audit(const char *id);                              /* 0 = the folder is within the limits; else <0 and u2t_err() says why. Plain files only (no links, no nested folders but icons/), counted and sized. */
int  u2t_card_begin(void);                                   /* hold the card for a read (nonzero = ok), then u2t_card_end */
void u2t_card_end(void);
int  u2t_keep(const u2_theme_t *t);                         /* remember as the kept theme (NULL = back to the default); 0 ok */
int  u2t_kept(u2_theme_t *t);                               /* the kept theme: 1 if there is one */
#endif
