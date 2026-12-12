/* SPDX-License-Identifier: GPL-3.0-or-later */
/* ui2_skin: how a theme's pictures become widgets (see ui2_skin.h). Split out of ui2.c unchanged: panels (nine-slice) with overdraw, the cutout layers and role binding,
 * sprites, dots. */
#include "ui2_skin.h"
#include "ui2_icons.h"
#include "ui2_cut.h"
#define U2_SLOTS_TABLE
#include "ui2_slots.h"   /* CUT_ROLE: which role colour each slot's magenta takes (generated from elements.json) */
#include <math.h>
#include <string.h>

/* a nine-slice: the picture is stretched once into a buffer of the object's size (corners keep their pixels, edges and middle stretch), shown as one image,
 * and follows the object's size by image scale (a pulse) */
/* overdraw: a picture may extend past its button's box (up to 2.5x). LVGL clips children to their parent, so the box and every non-scrolling ancestor above it stop clipping;
 * the picture is never clickable, so taps still use the box. A scrolling ancestor keeps clipping (a list must). */
/* LVGL 9.2.2: OVERFLOW_VISIBLE only widens a box's clip by its ext draw size (0 for a plain box), so the flag alone still cut a picture off at its box: every opened box also reports an ext draw size that covers the largest overdraw (a sprite grows 0.75x each side, at most 270 px) */
#define U2_BLEED_EXT 280
static void bleed_ext_cb(lv_event_t *e){ lv_event_set_ext_draw_size(e, U2_BLEED_EXT); }
void skin_ovf(lv_obj_t *a){
    lv_obj_add_flag(a, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
    uint32_t n = lv_obj_get_event_count(a); for(uint32_t i = 0; i < n; i++) if(lv_event_dsc_get_cb(lv_obj_get_event_dsc(a, i)) == bleed_ext_cb) return;
    lv_obj_add_event_cb(a, bleed_ext_cb, LV_EVENT_REFR_EXT_DRAW_SIZE, NULL); lv_obj_refresh_ext_draw_size(a);
}
void skin_bleed_open(lv_obj_t *o){ for(lv_obj_t *a = o; a; a = lv_obj_get_parent(a)){ if(a != o && lv_obj_has_flag(a, LV_OBJ_FLAG_SCROLLABLE)) break; skin_ovf(a); } }
typedef struct { lv_draw_buf_t *buf; lv_obj_t *img; int w0, h0, bw, bh; } ns_t;   /* w0,h0: the box; bw,bh: the stretched picture (the box plus the overdraw on every side) */
/* the stretched picture is shared by every box of the same picture and size (a queue of rows is one buffer, not one each); freed with its last box */
#define NSC_N 12
static struct { const u2_img_t *im; int w, h, ref, ser; lv_draw_buf_t *buf; } g_nsc[NSC_N]; static int g_nsc_ser;   /* g_nsc_ser: bumped by every theme change, so a picture at the same address is never mistaken for the old one */
static void nsc_put(lv_draw_buf_t *b){ for(int i = 0; i < NSC_N; i++) if(g_nsc[i].buf == b){ if(--g_nsc[i].ref <= 0){ lv_draw_buf_destroy(b); memset(&g_nsc[i], 0, sizeof g_nsc[i]); } return; } lv_draw_buf_destroy(b); }
static void ns_lay(lv_event_t *e){
    lv_obj_t *o = lv_event_get_current_target(e); if(lv_event_get_target(e) != o) return; ns_t *n = lv_event_get_user_data(e);
    int W = lv_obj_get_width(o), H = lv_obj_get_height(o);
    lv_obj_set_pos(n->img, (W - n->bw) / 2, (H - n->bh) / 2); lv_image_set_scale_x(n->img, 256 * W / n->w0); lv_image_set_scale_y(n->img, 256 * H / n->h0);
}
static void ns_del(lv_event_t *e){ ns_t *n = lv_event_get_user_data(e); if(n->buf) nsc_put(n->buf); lv_free(n); }
static uint32_t ns_px(const u2_img_t *im, int x, int y){
    int w = im->d.header.w; if(im->d.header.cf == LV_COLOR_FORMAT_ARGB8888) return ((const uint32_t *)im->buf)[y * w + x];
    uint16_t v = ((const uint16_t *)im->buf)[y * w + x]; uint32_t r = (v >> 11) * 255 / 31, g = ((v >> 5) & 63) * 255 / 63, b = (v & 31) * 255 / 31; return 0xff000000u | r << 16 | g << 8 | b;
}
static void ns_stretch(lv_draw_buf_t *buf, const u2_img_t *im, int W, int H){
    int w = im->d.header.w, h = im->d.header.h, ms = im->slice, md = ms; if(md > W / 2) md = W / 2; if(md > H / 2) md = H / 2; if(md < 1) md = 1;
    for(int y = 0; y < H; y++){ uint32_t *row = (uint32_t *)((uint8_t *)buf->data + (size_t)y * buf->header.stride);
        int sy = y < md ? y * ms / md : y >= H - md ? h - 1 - (H - 1 - y) * ms / md : ms + (y - md) * (h - 2 * ms) / (H - 2 * md > 0 ? H - 2 * md : 1);
        for(int x = 0; x < W; x++){ int sx = x < md ? x * ms / md : x >= W - md ? w - 1 - (W - 1 - x) * ms / md : ms + (x - md) * (w - 2 * ms) / (W - 2 * md > 0 ? W - 2 * md : 1); row[x] = ns_px(im, sx < 0 ? 0 : sx >= w ? w - 1 : sx, sy < 0 ? 0 : sy >= h ? h - 1 : sy); } }

    lv_draw_buf_invalidate_cache(buf, NULL);
}
static lv_obj_t *ns_attach(lv_obj_t *o, const u2_img_t *im){
    lv_obj_update_layout(o);   /* the size is only known after a layout pass */
    int W = lv_obj_get_width(o), H = lv_obj_get_height(o), ms = im->slice, md = ms; if(W < 2 || H < 2) return NULL;
    if(md > W / 2) md = W / 2; if(md > H / 2) md = H / 2; if(md < 1) return NULL;   /* a box smaller than twice the corners: the corners shrink with it */
    int bl = im->bl, BW = W + 2 * bl, BH = H + 2 * bl;
    ns_t *n = lv_malloc(sizeof *n); lv_memzero(n, sizeof *n); n->w0 = W; n->h0 = H; n->bw = BW; n->bh = BH;
    for(int i = 0; i < NSC_N; i++) if(g_nsc[i].buf && g_nsc[i].im == im && g_nsc[i].ser == g_nsc_ser && g_nsc[i].w == BW && g_nsc[i].h == BH){ g_nsc[i].ref++; n->buf = g_nsc[i].buf; break; }
    if(!n->buf){
    n->buf = lv_draw_buf_create(BW, BH, LV_COLOR_FORMAT_ARGB8888, 0);
    if(!n->buf){ lv_free(n); return NULL; }
    ns_stretch(n->buf, im, BW, BH);
    int sl = -1; for(int i = 0; i < NSC_N; i++) if(!g_nsc[i].buf){ sl = i; break; }
    if(sl >= 0){ g_nsc[sl].im = im; g_nsc[sl].ser = g_nsc_ser; g_nsc[sl].w = BW; g_nsc[sl].h = BH; g_nsc[sl].ref = 1; g_nsc[sl].buf = n->buf; }   /* a full cache just means this one is private (nsc_put frees an unknown buffer) */
    }
    n->img = lv_image_create(o); lv_image_set_src(n->img, n->buf); lv_obj_remove_flag(n->img, LV_OBJ_FLAG_CLICKABLE); lv_obj_set_pos(n->img, -bl, -bl); if(bl) skin_bleed_open(o);
    lv_obj_add_event_cb(o, ns_lay, LV_EVENT_SIZE_CHANGED, n); lv_obj_add_event_cb(o, ns_del, LV_EVENT_DELETE, n); return n->img;
}
/* skin_box: a theme's nine-slice for a named slot replaces the box's own fill (the box keeps its size, taps, pulse). Returns the picture or NULL when the theme has none. */
/* a box's size: read from its own style when that is plain pixels (no layout pass: a layout pass in the middle of a build would settle things the stock build leaves for later, e.g. a list's first frame), else from a layout */
static void box_wh(lv_obj_t *b, int *W, int *H){
    int32_t w = lv_obj_get_style_width(b, 0), h = lv_obj_get_style_height(b, 0);
    if(!LV_COORD_IS_PX(w) || !LV_COORD_IS_PX(h) || w < 1 || h < 1){ lv_obj_update_layout(b); *W = lv_obj_get_width(b); *H = lv_obj_get_height(b); } else { *W = w; *H = h; }
}
static lv_obj_t *cut_nine(lv_obj_t *b, const u2_img_t *ns, const char *slot);
lv_obj_t *skin_box(lv_obj_t *b, const char *slot){
    const u2_img_t *ns = u2_nine(slot); if(!ns || !b) return NULL;
    { lv_obj_t *cn = cut_nine(b, ns, slot); if(cn){ lv_obj_set_style_bg_opa(b, LV_OPA_TRANSP, 0); lv_obj_set_style_shadow_opa(b, 0, 0); return cn; } }   /* a cutout theme: the magenta areas take the slot's role colour */
    int sv = g_nobind; g_nobind = 1; lv_obj_t *im = ns_attach(b, ns); if(im){ lv_obj_set_style_bg_opa(b, LV_OPA_TRANSP, 0); lv_obj_set_style_shadow_opa(b, 0, 0); } g_nobind = sv; return im;
}
/* a picture whose middle is the fill key (magenta, solid) is a cutout drawn in the one colour the code would have used: shown in that colour, as the stock shape was */
static int pic_white(const lv_image_dsc_t *d){
    if(!d || !d->data || d->header.cf != LV_COLOR_FORMAT_ARGB8888) return 0; const uint8_t *q = (const uint8_t *)d->data + (size_t)(d->header.h / 2) * d->header.stride + (d->header.w / 2) * 4;
    float L; return q[3] > 240 && u2_cut_key(q[2], q[1], q[0], &L) > .95f;
}
void skin_tint(lv_obj_t *im, const lv_image_dsc_t *d, uint32_t rgb){ if(g_tov && g_tov->ver >= 3 && pic_white(d)){ lv_obj_set_style_image_recolor(im, C(rgb), 0); lv_obj_set_style_image_recolor_opa(im, LV_OPA_COVER, 0); } }
/* skin_dot: a marker row's dot. With "doton"/"dotoff" pictures (16 px) in the theme the dot shows the one for its state, scaled to the dot's size; otherwise its fill colour is the state. */
static void dot_as(lv_obj_t *d, int on, uint32_t col_on, uint32_t col_off, const char *sa, const char *sz, int sw){
    const lv_image_dsc_t *a = u2_sprite(sa, sw), *z = u2_sprite(sz, sw);
    if(!a || !z){ if(sw != U2W_DOTON){ dot_as(d, on, col_on, col_off, "doton", "dotoff", U2W_DOTON); return; } lv_obj_set_style_bg_color(d, C(on ? col_on : col_off), 0); return; }
    lv_obj_set_style_bg_opa(d, LV_OPA_TRANSP, 0);
    int w = lv_obj_get_width(d); if(w < 2) w = S(9); lv_obj_t *im = lv_obj_get_child_count(d) ? lv_obj_get_child(d, 0) : NULL;
    if(!im){ im = lv_image_create(d); lv_obj_remove_flag(im, LV_OBJ_FLAG_CLICKABLE); lv_image_set_pivot(im, 0, 0); lv_obj_set_pos(im, 0, 0); }
    lv_image_set_src(im, on ? a : z); lv_image_set_scale(im, 256 * w / sw); skin_tint(im, on ? a : z, on ? col_on : col_off);
    skin_place(im, on ? sa : sz, sw, 0, 0, w, sw, d);   /* drawn past its box: the offset scales with the dot */
}
void skin_dot(lv_obj_t *d, int on, uint32_t col_on, uint32_t col_off){ dot_as(d, on, col_on, col_off, "doton", "dotoff", U2W_DOTON); }
void skin_dot_dial(lv_obj_t *d, int on, uint32_t col_on, uint32_t col_off){ dot_as(d, on, col_on, col_off, "dialdoton", "dialdotoff", U2W_DIALDOTON); }   /* the Speed Dial's own page dots, else the shared ones */
/* ---- cutout pictures as widgets --------------------------------------------------------------------------------------------------
 * A theme picture for a slot that has a FILL ROLE is drawn by the cutout rule (ui2_cut.h): the magenta (fill key) areas take the role's colour (and follow it live as the
 * theme fades), drawn colours stay as drawn. Opt-in: only a theme that declares format_version 3 (older themes keep their art as drawn). One table says which
 * role each slot fills; tools/theme/check_registry.py checks it against elements.json. */
static int cut_role_of(const char *slot){ for(unsigned i = 0; i < sizeof CUT_ROLE / sizeof *CUT_ROLE; i++) if(!strcmp(CUT_ROLE[i].slot, slot)) return CUT_ROLE[i].role; return -1; }
static void cut_del(lv_event_t *e){ u2_cut_t *c = lv_event_get_user_data(e); u2_cut_free(c); lv_free(c); }
static lv_obj_t *cut_layer(lv_obj_t *p, lv_draw_buf_t *b, int role, uint32_t rgb){   /* one layer: tinted by a role (bound, so it follows the theme) or a fixed colour */
    lv_obj_t *im = lv_image_create(p); lv_image_set_src(im, b); lv_obj_remove_flag(im, LV_OBJ_FLAG_CLICKABLE); lv_obj_set_pos(im, 0, 0);
    if(b->header.cf == LV_COLOR_FORMAT_A8){ lv_obj_set_style_image_recolor_opa(im, LV_OPA_COVER, 0);
        if(role == RL_OVL){ lv_obj_set_style_image_recolor(im, C(OVC_), 0); lv_obj_set_style_opa(im, OVA_, 0); }
        else { lv_obj_set_style_image_recolor(im, role >= 0 ? C(((const uint32_t *)u2r())[role]) : C(rgb), 0); if(role >= 0) u2_bind(im, 1, role, 0); } }
    return im;
}
/* a picture for `slot` (a sprite of width w): returns the widget, or NULL if the theme has none. Not a cutout theme or no role: the plain picture, as before. */
lv_obj_t *skin_sprite(lv_obj_t *p, const char *slot, int w, int x, int y){
    const u2_img_t *ui = u2_sprite_img(slot, w); if(!ui) return NULL; const lv_image_dsc_t *src = &ui->d; int role = cut_role_of(slot);
    int ox = ui->trim ? ui->ox : 0, oy = ui->trim ? ui->oy : 0;   /* a picture drawn past the button: its offset against the button's own w x w box (taps keep using the box) */
    if(ui->trim) skin_bleed_open(p);
    u2_cut_t *c = NULL;
    if(role >= 0 && g_tov && g_tov->ver >= 3){ c = lv_malloc(sizeof *c); if(u2_cut_split(src, c) != 0){ lv_free(c); c = NULL; } }
    if(!c){
        if(!ui->trim){ lv_obj_t *im = lv_image_create(p); lv_image_set_src(im, src); lv_obj_set_pos(im, x, y); return im; }
        lv_obj_t *o = lv_obj_create(p); lv_obj_remove_style_all(o); lv_obj_set_size(o, w, w); lv_obj_set_pos(o, x, y); lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE); skin_ovf(o);
        lv_obj_t *im = lv_image_create(o); lv_image_set_src(im, src); lv_obj_set_pos(im, ox, oy); lv_obj_remove_flag(im, LV_OBJ_FLAG_CLICKABLE); return o;
    }
    lv_obj_t *o = lv_obj_create(p); lv_obj_remove_style_all(o); lv_obj_set_size(o, ui->trim ? w : c->w, ui->trim ? w : c->h); lv_obj_set_pos(o, x, y); lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE); skin_ovf(o);
    int sv = g_nobind; g_nobind = 0; lv_obj_t *l;
    if(c->fill){ l = cut_layer(o, c->fill, role, 0); lv_obj_set_pos(l, ox, oy); }
    if(c->shade){ l = cut_layer(o, c->shade, -1, 0x000000); lv_obj_set_pos(l, ox, oy); }
    if(c->lit){ l = cut_layer(o, c->lit, -1, 0); lv_obj_set_pos(l, ox, oy); }
    g_nobind = sv; lv_obj_add_event_cb(o, cut_del, LV_EVENT_DELETE, c); return o;
}
/* the same for a nine-slice panel: stretched to the box once, then split into its layers (a private copy: panels are few, the queue's rows use the plain shared picture) */
static lv_obj_t *cut_nine(lv_obj_t *b, const u2_img_t *ns, const char *slot){
    int role = cut_role_of(slot); if(role < 0 || !g_tov || g_tov->ver < 3) return NULL;
    int bw, bh; box_wh(b, &bw, &bh); int bl = ns->bl, W = bw + 2 * bl, H = bh + 2 * bl; if(W < 2 || H < 2) return NULL;
    lv_draw_buf_t *buf = lv_draw_buf_create(W, H, LV_COLOR_FORMAT_ARGB8888, 0); if(!buf) return NULL; ns_stretch(buf, ns, W, H);
    u2_cut_t *c = lv_malloc(sizeof *c); int rc = u2_cut_split((const lv_image_dsc_t *)buf, c); lv_draw_buf_destroy(buf); if(rc != 0){ lv_free(c); return NULL; }
    lv_obj_t *o = lv_obj_create(b); lv_obj_remove_style_all(o); lv_obj_set_size(o, W, H); lv_obj_set_pos(o, -bl, -bl); lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE); lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE); if(bl) skin_bleed_open(b);
    int sv = g_nobind; g_nobind = 0;
    if(c->fill) cut_layer(o, c->fill, role, 0);
    if(c->shade) cut_layer(o, c->shade, -1, 0x000000);
    if(c->lit) cut_layer(o, c->lit, -1, 0);
    g_nobind = sv; lv_obj_add_event_cb(o, cut_del, LV_EVENT_DELETE, c); return o;
}
int skin_haskey(const lv_image_dsc_t *d){   /* a glyph picture with any fill-key (magenta) pixel is tinted as a whole in the colour the code would have used */
    if(!d || !d->data || d->header.cf != LV_COLOR_FORMAT_ARGB8888 || !g_tov || g_tov->ver < 3) return 0;
    for(int y = 0; y < d->header.h; y++){ const uint8_t *r = (const uint8_t *)d->data + (size_t)y * d->header.stride; for(int x = 0; x < d->header.w; x++){ float L; if(r[x * 4 + 3] > 200 && u2_cut_key(r[x * 4 + 2], r[x * 4 + 1], r[x * 4], &L) > .95f) return 1; } }
    return 0;
}
void skin_theme_changed(void){ g_nsc_ser++; }
lv_obj_t *skin_nine_attach(lv_obj_t *o, const u2_img_t *im){ return ns_attach(o, im); }
lv_draw_buf_t *skin_nine_mask(lv_obj_t *box, const u2_img_t *ns){   /* the picture is only the SHAPE of the panel: its alpha, stretched to the box, without the stored overdraw margin */
    int W, H; box_wh(box, &W, &H); if(W <= 1 || H <= 1) return NULL;
    int bl = ns->bl; lv_draw_buf_t *ab = lv_draw_buf_create(W + 2 * bl, H + 2 * bl, LV_COLOR_FORMAT_ARGB8888, 0), *m = lv_draw_buf_create(W, H, LV_COLOR_FORMAT_A8, 0);
    if(!ab || !m){ if(ab) lv_draw_buf_destroy(ab); if(m) lv_draw_buf_destroy(m); return NULL; }
    ns_stretch(ab, ns, W + 2 * bl, H + 2 * bl);
    for(int y = 0; y < H; y++){ const uint8_t *r = (const uint8_t *)ab->data + (size_t)(y + bl) * ab->header.stride + bl * 4; uint8_t *o = (uint8_t *)m->data + (size_t)y * m->header.stride; for(int x = 0; x < W; x++) o[x] = r[x * 4 + 3]; }
    lv_draw_buf_invalidate_cache(m, NULL); lv_draw_buf_destroy(ab); return m;
}
void skin_place(lv_obj_t *im, const char *slot, int w, int x, int y, int num, int den, lv_obj_t *open){
    const u2_img_t *u = u2_sprite_img(slot, w); int trim = u && u->trim;
    lv_obj_set_pos(im, x + (trim ? u->ox * num / den : 0), y + (trim ? u->oy * num / den : 0)); if(trim && open) skin_bleed_open(open);
}
