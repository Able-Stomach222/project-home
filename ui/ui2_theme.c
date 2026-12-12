/* SPDX-License-Identifier: GPL-3.0-or-later */
/* ui2_theme.c - the "disc" theme kit: the ui2 look for every stock screen EXCEPT Settings (which stays stock).
 * Rebuilt from the compiled object after the source was overwritten by mistake; behaviour matches that object. */
#include "theme.h"
#include "theme_kit.h"
#include "screens.h"

/* the Settings screens (and what hangs off them) keep the stock look */
static int disc_in_settings(lv_obj_t *o){
    static const int S[] = { SCR_SETTINGS, SCR_SETTING_DETAIL, SCR_SETLIST, SCR_QSCONFIG, SCR_DATETIME, SCR_COLORPICK, SCR_WIFI, SCR_WIFI_INFO,
                             SCR_BT, SCR_BT_INFO, SCR_LASTFM, SCR_DEBUG, SCR_DEVICE_NAMES, SCR_CUSTOM_PICKER, SCR_CUSTOM_PAGE,
                             SCR_CUSTOM_OVERLAYS, SCR_CUSTOM_FONT, SCR_CUSTOM_PREVIEW, SCR_EQ };
    lv_obj_t *top = o;
    if(o) for(int n = 24; n; n--){
        lv_obj_t *p = lv_obj_get_parent(top);
        if(!p || p == lv_screen_active() || !lv_obj_get_parent(p)) break;
        top = p;
    }
    for(unsigned i = 0; i < sizeof S / sizeof S[0]; i++) if(screen_get_root(S[i]) == top) return 1;
    return 0;
}
static int solid_bg(lv_obj_t *o){ return lv_obj_get_style_bg_opa(o, 0) > LV_OPA_10; }   /* a filled control, not a bare one */

static void disc_style(lv_obj_t *o, kit_role_t r){
    if(disc_in_settings(o)) return;
    switch(r){
    case KIT_BUTTON: case KIT_ICON_BUTTON:
        if(!solid_bg(o)) return;
        lv_obj_set_style_radius(o, LV_RADIUS_CIRCLE, 0); lv_obj_set_style_border_width(o, 0, 0); lv_obj_set_style_shadow_width(o, 0, 0); break;
    case KIT_ROLLER: case KIT_TEXTAREA:
        lv_obj_set_style_radius(o, 14, 0); lv_obj_set_style_radius(o, 10, LV_PART_SELECTED); break;
    case KIT_SLIDER: case KIT_BAR:
        lv_obj_set_style_radius(o, LV_RADIUS_CIRCLE, 0); lv_obj_set_style_radius(o, LV_RADIUS_CIRCLE, LV_PART_INDICATOR); lv_obj_set_style_radius(o, LV_RADIUS_CIRCLE, LV_PART_KNOB); break;
    case KIT_POPUP:
        lv_obj_set_style_radius(o, 22, 0);
        if(solid_bg(o)) lv_obj_set_style_border_width(o, 0, 0);
        break;
    case KIT_TITLE: case KIT_ROW_TEXT:
        lv_obj_set_style_text_color(o, theme_color(THEME_CLR_TEXT_PRIMARY), 0); break;
    case KIT_KEYBOARD:
        lv_obj_set_style_radius(o, 10, LV_PART_ITEMS); lv_obj_set_style_border_width(o, 0, LV_PART_ITEMS); break;
    case KIT_ROW: {
        uint32_t i = lv_obj_get_index(o);
        lv_obj_set_style_radius(o, 3, 0);
        lv_obj_set_style_bg_color(o, theme_color_from_rgb((i & 1) ? 0x181a22 : 0x1f212c), 0);   /* alternate rows, flat */
        lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0); lv_obj_set_style_border_width(o, 0, 0);
        lv_obj_set_style_bg_color(o, theme_color(THEME_CLR_SURFACE_RAISED), LV_STATE_PRESSED);
        break; }
    case KIT_CARD:
        if(!solid_bg(o)) return;
        lv_obj_set_style_radius(o, 14, 0); lv_obj_set_style_border_width(o, 0, 0); break;
    case KIT_ROW_SUB: case KIT_SECTION:
        lv_obj_set_style_text_color(o, theme_color(THEME_CLR_TEXT_MUTED), 0); break;
    case KIT_ROW_CHEVRON:
        lv_obj_set_style_text_color(o, theme_color(THEME_CLR_TEXT_DISABLED), 0); break;
    default: break;
    }
}
const theme_kit_t theme_kit_disc = { .id = "disc", .style = disc_style };
