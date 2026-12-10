// Galleria app (fork esp32-watch): the images saved by the Studio app (/sdcard/upload) and the
// built-in wallpaper.
//   list    newest first; the wallpaper in use is marked; tap one to see it
//   detail  the image as it looks behind the clock, "Usa come sfondo", "Elimina" (tap twice)
// PWR goes back from the detail to the list. Reading and decoding run on the media task
// (pet_media.c): the list stays scrollable and the preview appears when it is ready.
// Runs in tools/uisim, which fakes the card.
#include <stdio.h>
#include <string.h>

#include "fonts/pet_fonts.h"
#include "lvgl.h"
#include "pet_priv.h"

#define BG 0x1a1c2c
#define INK 0xf4f4f4
#define DIM 0x94b0c2
#define GOOD 0x38b764
#define BAD 0xb13e53
#define GOLD 0xffcd75
#define ITEM 0x262b44
#define CURRENT 0x1f7a8c
#define CONFIRM_MS 3000

typedef enum { V_LIST, V_DETAIL } view_t;

static lv_obj_t *s_scr, *s_list_view, *s_detail_view, *s_list, *s_status;
static lv_obj_t *s_img, *s_loading, *s_name, *s_use, *s_del, *s_del_lbl;
static lv_image_dsc_t s_dsc;
static lv_timer_t *s_tick;
static view_t s_v;
static char s_sel[MEDIA_NAME];       // the image on the detail view ("" = built-in)
static bool s_want_preview, s_preview_shown, s_want_list, s_waiting;
static uint32_t s_seen = 0xffffffffu, s_list_seq = 0xffffffffu;
static int64_t s_confirm_until;      // "Elimina" was tapped once (lv_tick ms)

static lv_obj_t *label(lv_obj_t *parent, const lv_font_t *font, uint32_t color, const char *text)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(l, text);
    return l;
}

static lv_obj_t *button(lv_obj_t *parent, const char *text, int w, uint32_t color, lv_event_cb_t cb, lv_obj_t **lbl)
{
    lv_obj_t *b = lv_button_create(parent);
    lv_obj_set_size(b, w, 60);
    lv_obj_set_style_bg_color(b, lv_color_hex(color), 0);
    lv_obj_set_style_bg_color(b, lv_color_darken(lv_color_hex(color), LV_OPA_30), LV_STATE_PRESSED);
    lv_obj_set_style_radius(b, 18, 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *l = label(b, &pet_font_m, INK, text);
    lv_obj_center(l);
    if (lbl) {
        *lbl = l;
    }
    return b;
}

static void show(view_t v)
{
    s_v = v;
    if (v == V_LIST) {
        lv_obj_remove_flag(s_list_view, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(s_detail_view, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(s_list_view, LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(s_detail_view, LV_OBJ_FLAG_HIDDEN);
    }
}

static void request_list(void) { s_want_list = !media_request(MEDIA_LIST, NULL); }

// ---------- detail ----------

static void reset_delete(void)
{
    s_confirm_until = 0;
    lv_label_set_text(s_del_lbl, T("Elimina"));
}

static void open_detail(const char *name)
{
    snprintf(s_sel, sizeof(s_sel), "%s", name);
    lv_obj_add_flag(s_img, LV_OBJ_FLAG_HIDDEN);   // before the media task writes the buffer
    s_preview_shown = false;
    lv_label_set_text(s_loading, T("Carico..."));
    lv_obj_remove_flag(s_loading, LV_OBJ_FLAG_HIDDEN);
    lv_label_set_text(s_name, name[0] ? name : T("Sfondo predefinito"));
    if (name[0]) {
        lv_obj_remove_flag(s_del, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(s_del, LV_OBJ_FLAG_HIDDEN);
    }
    reset_delete();
    s_want_preview = !media_request(MEDIA_PREVIEW, s_sel);
    show(V_DETAIL);
}

static void on_item(lv_event_t *e)
{
    const lv_obj_t *b = lv_event_get_target(e);
    const lv_obj_t *l = lv_obj_get_child(b, 0);
    const char *text = lv_label_get_text(l);
    if (lv_obj_get_user_data((lv_obj_t *)b) == NULL) {
        open_detail("");   // the built-in wallpaper
    } else {
        open_detail(text[0] == '*' ? text + 2 : text);
    }
}

static void on_back(lv_event_t *e)
{
    (void)e;
    show(V_LIST);
}

static void on_use(lv_event_t *e)
{
    (void)e;
    if (media_request(MEDIA_SET_WALLPAPER, s_sel)) {
        s_waiting = true;
        lv_label_set_text(s_status, T("Imposto lo sfondo..."));
        show(V_LIST);
    }
}

static void on_delete(lv_event_t *e)
{
    (void)e;
    const int64_t now = lv_tick_get();
    if (!s_confirm_until || now > s_confirm_until) {
        s_confirm_until = now + CONFIRM_MS;
        lv_label_set_text(s_del_lbl, T("Sicuro?"));
        return;
    }
    reset_delete();
    if (media_request(MEDIA_DELETE, s_sel)) {
        s_waiting = true;
        lv_obj_add_flag(s_img, LV_OBJ_FLAG_HIDDEN);
        lv_label_set_text(s_status, T("Elimino..."));
        show(V_LIST);
    }
}

// ---------- list ----------

static lv_obj_t *item(const char *text, bool current, bool file)
{
    lv_obj_t *b = lv_button_create(s_list);
    lv_obj_set_size(b, 320, 54);
    lv_obj_set_style_bg_color(b, lv_color_hex(current ? CURRENT : ITEM), 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(0x3b5dc9), LV_STATE_PRESSED);
    lv_obj_set_style_radius(b, 14, 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_set_user_data(b, file ? (void *)1 : NULL);
    lv_obj_add_event_cb(b, on_item, LV_EVENT_CLICKED, NULL);
    lv_obj_t *l = lv_label_create(b);
    lv_obj_set_style_text_font(l, &pet_font_m, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(INK), 0);
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
    lv_obj_set_width(l, 290);
    char t[MEDIA_NAME + 2];
    snprintf(t, sizeof(t), "%s%s", current ? "* " : "", text);
    lv_label_set_text(l, t);
    lv_obj_center(l);
    return b;
}

static void fill_list(void)
{
    lv_obj_clean(s_list);
    static media_state_t m;   // ~1.7 KB: static, not on the LVGL task's stack
    pet_lock();
    m = g_media;
    pet_unlock();
    item(T("Sfondo predefinito"), !m.wallpaper[0], false);
    for (int i = 0; i < m.n_files; i++) {
        item(m.files[i], !strcmp(m.files[i], m.wallpaper), true);
    }
    if (!m.n_files) {
        lv_obj_t *l = label(s_list, &pet_font_s, DIM,
                            m.sd_ok ? T("Nessuna immagine: caricale con l'app Studio") : T("Inserisci una microSD"));
        lv_obj_set_width(l, 300);
        lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
    }
}

// ---------- tick ----------

static void tick_cb(lv_timer_t *t)
{
    (void)t;
    pet_lock();
    const uint32_t seq = g_media.seq;
    const uint8_t job = g_media.job;
    const bool preview_ok = g_media.preview_ok && !strcmp(g_media.preview_name, s_sel);
    const bool preview_done = !strcmp(g_media.preview_name, s_sel);
    char msg[sizeof(g_media.msg)];
    memcpy(msg, g_media.msg, sizeof(msg));
    pet_unlock();

    if (s_confirm_until && lv_tick_get() > s_confirm_until) {
        reset_delete();
    }
    if (job == MEDIA_NONE) {   // retry what the busy media task refused
        if (s_want_list) {
            request_list();
            return;
        }
        if (s_want_preview && s_v == V_DETAIL) {
            s_want_preview = !media_request(MEDIA_PREVIEW, s_sel);
            return;
        }
    }
    if (seq == s_seen) {
        return;
    }
    s_seen = seq;
    if (job != MEDIA_NONE) {
        return;   // wait for the end of the job
    }
    if (s_waiting) {
        s_waiting = false;
        lv_label_set_text(s_status, T(msg));
        fill_list();
        s_list_seq = seq;
    } else if (s_list_seq == 0xffffffffu) {   // the first list after open
        fill_list();
        s_list_seq = seq;
        lv_label_set_text(s_status, T(msg));
    }
    if (s_v == V_DETAIL && !s_preview_shown && !s_want_preview) {
        if (preview_ok && g_media_preview) {
            s_dsc = (lv_image_dsc_t){.header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_RGB565,
                                                .w = FACE_W, .h = FACE_H, .stride = FACE_W * 2},
                                     .data_size = FACE_W * FACE_H * 2, .data = (const uint8_t *)g_media_preview};
            lv_image_cache_drop(&s_dsc);
            lv_image_set_src(s_img, &s_dsc);
            lv_obj_invalidate(s_img);
            lv_obj_remove_flag(s_img, LV_OBJ_FLAG_HIDDEN);
            lv_obj_add_flag(s_loading, LV_OBJ_FLAG_HIDDEN);
            s_preview_shown = true;
        } else if (preview_done) {
            lv_label_set_text(s_loading, msg[0] ? T(msg) : T("Immagine non leggibile"));
        }
    }
}

// ---------- build ----------

static lv_obj_t *view(void)
{
    lv_obj_t *v = lv_obj_create(s_scr);
    lv_obj_set_size(v, 410, 502);
    lv_obj_set_style_bg_opa(v, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(v, 0, 0);
    lv_obj_set_style_pad_all(v, 0, 0);
    lv_obj_remove_flag(v, LV_OBJ_FLAG_SCROLLABLE);
    return v;
}

static void build(void)
{
    s_scr = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(s_scr, lv_color_hex(BG), 0);
    lv_obj_set_style_bg_opa(s_scr, LV_OPA_COVER, 0);
    lv_obj_remove_flag(s_scr, LV_OBJ_FLAG_SCROLLABLE);

    s_list_view = view();
    lv_obj_t *t = label(s_list_view, &pet_font_l, GOLD, T("Galleria"));
    lv_obj_align(t, LV_ALIGN_TOP_MID, 0, 30);
    s_status = label(s_list_view, &pet_font_s, DIM, "");
    lv_obj_set_width(s_status, 330);
    lv_label_set_long_mode(s_status, LV_LABEL_LONG_WRAP);
    lv_obj_align(s_status, LV_ALIGN_TOP_MID, 0, 72);
    s_list = lv_obj_create(s_list_view);
    lv_obj_set_size(s_list, 350, 380);
    lv_obj_align(s_list, LV_ALIGN_TOP_MID, 0, 100);
    lv_obj_set_style_bg_opa(s_list, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(s_list, 0, 0);
    lv_obj_set_style_pad_all(s_list, 6, 0);
    lv_obj_set_style_pad_bottom(s_list, 60, 0);   // the last item scrolls above the rounded corners
    lv_obj_set_style_pad_row(s_list, 10, 0);
    lv_obj_set_flex_flow(s_list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(s_list, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scroll_dir(s_list, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(s_list, LV_SCROLLBAR_MODE_OFF);

    s_detail_view = view();
    lv_obj_set_style_bg_color(s_detail_view, lv_color_hex(BG), 0);
    lv_obj_set_style_bg_opa(s_detail_view, LV_OPA_COVER, 0);
    s_img = lv_image_create(s_detail_view);
    lv_obj_set_pos(s_img, 0, 0);
    lv_obj_remove_flag(s_img, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(s_img, LV_OBJ_FLAG_HIDDEN);
    s_loading = label(s_detail_view, &pet_font_m, DIM, T("Carico..."));
    lv_obj_set_width(s_loading, 320);
    lv_label_set_long_mode(s_loading, LV_LABEL_LONG_WRAP);
    lv_obj_center(s_loading);
    s_name = label(s_detail_view, &pet_font_s, INK, "");
    lv_obj_set_style_bg_color(s_name, lv_color_hex(BG), 0);
    lv_obj_set_style_bg_opa(s_name, LV_OPA_70, 0);
    lv_obj_set_style_pad_hor(s_name, 12, 0);
    lv_obj_set_style_pad_ver(s_name, 6, 0);
    lv_obj_set_style_radius(s_name, 12, 0);
    lv_label_set_long_mode(s_name, LV_LABEL_LONG_DOT);
    lv_obj_set_width(s_name, 280);
    lv_obj_align(s_name, LV_ALIGN_TOP_MID, 0, 28);
    lv_obj_t *back = button(s_detail_view, "<", 64, ITEM, on_back, NULL);
    lv_obj_align(back, LV_ALIGN_BOTTOM_LEFT, 34, -36);
    s_use = button(s_detail_view, T("Usa come sfondo"), 170, GOOD, on_use, NULL);
    lv_obj_align(s_use, LV_ALIGN_BOTTOM_LEFT, 108, -36);
    s_del = button(s_detail_view, T("Elimina"), 92, BAD, on_delete, &s_del_lbl);
    lv_obj_align(s_del, LV_ALIGN_BOTTOM_LEFT, 288, -36);
    show(V_LIST);
}

// ---------- entry points (pet_priv.h) ----------

void gallery_app_open(void)
{
    if (!s_scr) {
        build();
    }
    show(V_LIST);
    lv_label_set_text(s_status, T("Leggo la microSD..."));
    s_seen = s_list_seq = 0xffffffffu;
    s_want_preview = s_waiting = false;
    request_list();
    lv_screen_load(s_scr);
    if (!s_tick) {
        s_tick = lv_timer_create(tick_cb, 150, NULL);
    }
}

void gallery_app_close(void)
{
    if (s_tick) {
        lv_timer_delete(s_tick);
        s_tick = NULL;
    }
    lv_obj_add_flag(s_img, LV_OBJ_FLAG_HIDDEN);
    s_want_preview = s_want_list = false;
}

bool gallery_app_back(void)
{
    if (s_v == V_DETAIL) {
        show(V_LIST);
        return true;
    }
    return false;
}
