/* SPDX-License-Identifier: GPL-3.0-or-later */
/* ui2_int: what ui2.c shares with the files split out of it (ui2_skin.c): the pixel scale, the palette roles, the colour binder. Internal; nothing outside ui2*.c includes it. */
#ifndef UI2_INT_H
#define UI2_INT_H
#include "lvgl/lvgl.h"
#include "ui2_themes.h"
#include "theme.h"
#define S(v) ((int)lrintf((float)(v) * 0.72f))   /* css px (the 500 px design) to panel px */
#define C(rgb) theme_color_from_rgb(rgb)
#define K_BG    0x15161b
#define K_LIGHT 0xf0f1f6
#define K_INK   0x15161b
/* cover-derived roles (the HTML builder's derived(): ground/row/surface/line over #0e0f13, muted text lifted to 4.6:1, accents lifted to 4.5:1) */
typedef struct { uint32_t bg, row, surf, line, text, mute, a1, a2; } u2_roles;
const u2_roles *u2r(void);          /* the live palette (eased between themes and covers) */
int cur_dark_cover(void);
int u2_inv_dark(void);            /* ... and the "Invert on dark covers" setting is on */           /* the cover under the UI is dark */
#define OVC_ (u2_inv_dark() ? 0xffffff : K_BG)   /* the cover-aware overlay colour ... */
#define OVT_ (u2_inv_dark() ? K_INK : K_LIGHT)   /* text and icons on that overlay: ink on the light glass of a dark cover */
#define OVM_ (u2_inv_dark() ? 0x3a3b44 : K_MUTE)
#define OVA_ (u2_inv_dark() ? 135 : 235)          /* ... and its opacity */
extern const u2_theme_t *g_tov;     /* the active theme (NULL = the stock look) */
extern int g_nobind;                /* while set, new widgets are not bound to a role colour */
void u2_bind(lv_obj_t *o, int kind, int r1, int r2);   /* kind 1 = image recolour, see bind_apply in ui2.c */
#endif
