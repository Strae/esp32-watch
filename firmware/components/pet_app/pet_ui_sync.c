// Meteo app (fork esp32-watch): weather and clock are synced by hand, never in the background.
//   main      what is set (Wi-Fi, CAP and town, last sync), "Sincronizza", "Wi-Fi", "CAP"
//   list      networks found by an active scan; tap one (open networks need no password)
//   password  on-screen keyboard; OK saves and syncs at once, to test it
//   CAP       number pad, 5 digits; the town is looked up at the next sync
// PWR goes back one view, BOOT on the main view syncs. The jobs run in radio_task
// (pet_weather.c); this file only reads g_net. Italian, no accents (pixel fonts).
// Runs in tools/uisim, which fakes the jobs.
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "fonts/pet_fonts.h"
#include "lvgl.h"
#include "pet_priv.h"

#define BG 0x1a1c2c
#define INK 0xf4f4f4
#define DIM 0x94b0c2
#define GOOD 0x38b764
#define BAD 0xef7d57
#define BLUE 0x3b5dc9

typedef enum { V_MAIN, V_LIST, V_PASS, V_CAP, V_COUNT } view_t;

static lv_obj_t *s_scr, *s_view[V_COUNT];
static lv_obj_t *s_info, *s_status, *s_sync_lbl;
static lv_obj_t *s_list, *s_list_msg;
static lv_obj_t *s_pass_title, *s_pass_ta, *s_pass_kb, *s_show_lbl;
static lv_obj_t *s_cap_ta, *s_cap_kb, *s_cap_msg;
static lv_timer_t *s_tick;
static view_t s_v;
static uint32_t s_seen = 0xffffffffu, s_seen_wx = 0xffffffffu;
static char s_pick[33];

// ---------- helpers ----------

static lv_obj_t *label(lv_obj_t *parent, const lv_font_t *font, uint32_t color, const char *text)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(l, text);
    return l;
}

static lv_obj_t *button(lv_obj_t *parent, const char *text, int w, int h, uint32_t color, lv_event_cb_t cb,
                        lv_obj_t **lbl)
{
    lv_obj_t *b = lv_button_create(parent);
    lv_obj_set_size(b, w, h);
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

static lv_obj_t *keyboard(lv_obj_t *parent, lv_obj_t *ta, lv_keyboard_mode_t mode, lv_event_cb_t cb)
{
    lv_obj_t *kb = lv_keyboard_create(parent);
    lv_obj_set_size(kb, 380, 250);
    lv_obj_align(kb, LV_ALIGN_BOTTOM_MID, 0, -24);
    lv_keyboard_set_mode(kb, mode);
    lv_keyboard_set_textarea(kb, ta);
    lv_obj_set_style_bg_color(kb, lv_color_hex(0x262b44), 0);
    lv_obj_set_style_radius(kb, 18, 0);
    lv_obj_set_style_text_font(kb, &pet_font_m, LV_PART_ITEMS);
    lv_obj_add_event_cb(kb, cb, LV_EVENT_READY, NULL);
    lv_obj_add_event_cb(kb, cb, LV_EVENT_CANCEL, NULL);
    return kb;
}

static lv_obj_t *text_area(lv_obj_t *parent, int w, const lv_font_t *font)
{
    lv_obj_t *ta = lv_textarea_create(parent);
    lv_obj_set_size(ta, w, LV_SIZE_CONTENT);
    lv_textarea_set_one_line(ta, true);
    lv_obj_set_style_text_font(ta, font, 0);
    lv_obj_set_style_bg_color(ta, lv_color_hex(0x262b44), 0);
    lv_obj_set_style_text_color(ta, lv_color_hex(INK), 0);
    lv_obj_set_style_border_color(ta, lv_color_hex(BLUE), 0);
    lv_obj_add_state(ta, LV_STATE_FOCUSED);   // shows the cursor
    return ta;
}

static void show(view_t v)
{
    for (int i = 0; i < V_COUNT; i++) {
        if (i == (int)v) {
            lv_obj_remove_flag(s_view[i], LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(s_view[i], LV_OBJ_FLAG_HIDDEN);
        }
    }
    s_v = v;
}

static void status(const char *text, uint32_t color)
{
    lv_label_set_text(s_status, text);
    lv_obj_set_style_text_color(s_status, lv_color_hex(color), 0);
}

// ---------- main view ----------

static void refresh_info(void)
{
    net_config_t c;
    net_config_get(&c);
    face_weather_t w;
    pet_lock();
    w = g_weather;
    pet_unlock();
    char cap[48], last[32];
    if (!c.cap[0]) {
        snprintf(cap, sizeof(cap), T("non impostato"));
    } else {
        snprintf(cap, sizeof(cap), "%s (%s)", c.cap, c.place[0] ? c.place : T("da cercare"));
    }
    if (w.valid) {
        const time_t t = (time_t)w.updated_local_s;
        struct tm tm;
        gmtime_r(&t, &tm);   // local seconds (watch_rtc)
        snprintf(last, sizeof(last), "%02d/%02d %02d:%02d", tm.tm_mday, tm.tm_mon + 1, tm.tm_hour, tm.tm_min);
    } else {
        snprintf(last, sizeof(last), T("mai"));
    }
    char b[160];
    snprintf(b, sizeof(b), T("Wi-Fi: %s\nCAP: %s\nUltimo sync: %s"), c.ssid[0] ? c.ssid : T("non configurato"), cap, last);
    lv_label_set_text(s_info, b);
}

static void start_sync(void)
{
    if (!net_request(NET_SYNC)) {
        status(T("Attendi: operazione in corso"), BAD);
    }
}

static void on_sync(lv_event_t *e)
{
    (void)e;
    start_sync();
}

static void on_wifi(lv_event_t *e)
{
    (void)e;
    lv_obj_clean(s_list);
    show(V_LIST);
    if (!net_request(NET_SCAN)) {
        lv_label_set_text(s_list_msg, T("Attendi la fine del sync"));
    } else {
        lv_label_set_text(s_list_msg, T("Cerco le reti..."));
    }
}

static void on_cap(lv_event_t *e)
{
    (void)e;
    net_config_t c;
    net_config_get(&c);
    lv_textarea_set_text(s_cap_ta, c.cap);
    lv_label_set_text(s_cap_msg, "");
    show(V_CAP);
}

static void build_main(lv_obj_t *v)
{
    lv_obj_t *t = label(v, &pet_font_l, 0xffcd75, T("Meteo e ora"));
    lv_obj_align(t, LV_ALIGN_TOP_MID, 0, 30);
    s_info = label(v, &pet_font_m, INK, "");
    lv_obj_set_width(s_info, 340);
    lv_label_set_long_mode(s_info, LV_LABEL_LONG_DOT);
    lv_obj_set_height(s_info, 96);
    lv_obj_align(s_info, LV_ALIGN_TOP_MID, 0, 84);
    lv_obj_t *b = button(v, T("Sincronizza"), 260, 70, GOOD, on_sync, &s_sync_lbl);
    lv_obj_align(b, LV_ALIGN_TOP_MID, 0, 192);
    b = button(v, T("Wi-Fi"), 150, 60, BLUE, on_wifi, NULL);
    lv_obj_set_pos(b, 50, 280);
    b = button(v, T("CAP"), 150, 60, BLUE, on_cap, NULL);
    lv_obj_set_pos(b, 210, 280);
    s_status = label(v, &pet_font_s, DIM, "");
    lv_obj_set_width(s_status, 320);
    lv_obj_align(s_status, LV_ALIGN_TOP_MID, 0, 360);
    lv_obj_t *a = label(v, &pet_font_s, DIM, T("Dati: Open-Meteo, OpenStreetMap"));
    lv_obj_align(a, LV_ALIGN_TOP_MID, 0, 424);
}

// ---------- network list ----------

static void on_pick(lv_event_t *e)
{
    const int i = (int)(intptr_t)lv_event_get_user_data(e);
    bool open = false;
    pet_lock();
    if (i < g_net.n_aps) {
        snprintf(s_pick, sizeof(s_pick), "%s", g_net.aps[i].ssid);
        open = g_net.aps[i].open;
    }
    pet_unlock();
    if (open) {
        net_config_set_wifi(s_pick, "");
        show(V_MAIN);
        start_sync();
        return;
    }
    lv_label_set_text_fmt(s_pass_title, T("Password di\n%s"), s_pick);
    lv_textarea_set_text(s_pass_ta, "");
    lv_textarea_set_password_mode(s_pass_ta, true);
    lv_label_set_text(s_show_lbl, T("Mostra"));
    lv_keyboard_set_mode(s_pass_kb, LV_KEYBOARD_MODE_TEXT_LOWER);
    show(V_PASS);
}

static void fill_list(void)
{
    lv_obj_clean(s_list);
    pet_lock();
    const int n = g_net.n_aps;
    net_ap_t aps[NET_MAX_APS];
    memcpy(aps, g_net.aps, sizeof(aps));
    pet_unlock();
    for (int i = 0; i < n; i++) {
        lv_obj_t *b = lv_button_create(s_list);
        lv_obj_set_size(b, 316, 52);
        lv_obj_set_style_bg_color(b, lv_color_hex(0x262b44), 0);
        lv_obj_set_style_bg_color(b, lv_color_hex(BLUE), LV_STATE_PRESSED);
        lv_obj_set_style_radius(b, 12, 0);
        lv_obj_set_style_shadow_width(b, 0, 0);
        lv_obj_add_event_cb(b, on_pick, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        lv_obj_t *l = label(b, &pet_font_m, INK, aps[i].ssid);
        lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
        lv_obj_set_size(l, 200, 26);   // one line, "..." when longer
        lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_LEFT, 0);
        lv_obj_align(l, LV_ALIGN_LEFT_MID, 0, 0);
        const char *q = aps[i].open ? T("aperta") : aps[i].rssi > -60 ? T("forte") : aps[i].rssi > -72 ? T("media") : T("debole");
        lv_obj_t *r = label(b, &pet_font_s, DIM, q);
        lv_obj_align(r, LV_ALIGN_RIGHT_MID, 0, 0);
    }
}

static void on_rescan(lv_event_t *e) { on_wifi(e); }

static void build_list(lv_obj_t *v)
{
    lv_obj_t *t = label(v, &pet_font_l, 0xffcd75, T("Reti Wi-Fi"));
    lv_obj_align(t, LV_ALIGN_TOP_MID, 0, 30);
    s_list = lv_obj_create(v);
    lv_obj_set_size(s_list, 344, 290);
    lv_obj_align(s_list, LV_ALIGN_TOP_MID, 0, 80);
    lv_obj_set_flex_flow(s_list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(s_list, 8, 0);
    lv_obj_set_style_pad_all(s_list, 6, 0);
    lv_obj_set_style_bg_opa(s_list, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(s_list, 0, 0);
    s_list_msg = label(v, &pet_font_s, DIM, "");
    lv_obj_align(s_list_msg, LV_ALIGN_TOP_MID, 0, 378);
    lv_obj_t *b = button(v, T("Cerca di nuovo"), 220, 54, BLUE, on_rescan, NULL);
    lv_obj_align(b, LV_ALIGN_TOP_MID, 0, 410);
}

// ---------- password ----------

static void on_pass_kb(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_CANCEL) {
        show(V_LIST);
        return;
    }
    net_config_set_wifi(s_pick, lv_textarea_get_text(s_pass_ta));
    lv_textarea_set_text(s_pass_ta, "");   // not kept on screen
    show(V_MAIN);
    refresh_info();
    start_sync();   // tests the password at once
}

static void on_show(lv_event_t *e)
{
    (void)e;
    const bool hidden = lv_textarea_get_password_mode(s_pass_ta);
    lv_textarea_set_password_mode(s_pass_ta, !hidden);
    lv_label_set_text(s_show_lbl, hidden ? T("Nascondi") : T("Mostra"));
}

static void build_pass(lv_obj_t *v)
{
    s_pass_title = label(v, &pet_font_m, INK, "");
    lv_obj_set_width(s_pass_title, 330);
    lv_label_set_long_mode(s_pass_title, LV_LABEL_LONG_DOT);
    lv_obj_align(s_pass_title, LV_ALIGN_TOP_MID, 0, 24);
    s_pass_ta = text_area(v, 226, &pet_font_m);
    lv_textarea_set_max_length(s_pass_ta, 63);
    lv_textarea_set_password_mode(s_pass_ta, true);
    lv_obj_set_pos(s_pass_ta, 48, 106);
    lv_obj_t *b = button(v, T("Mostra"), 104, 48, BLUE, on_show, &s_show_lbl);
    lv_obj_set_pos(b, 280, 106);
    s_pass_kb = keyboard(v, s_pass_ta, LV_KEYBOARD_MODE_TEXT_LOWER, on_pass_kb);
}

// ---------- CAP ----------

static void on_cap_kb(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_CANCEL) {
        show(V_MAIN);
        return;
    }
    const char *t = lv_textarea_get_text(s_cap_ta);
    bool ok = strlen(t) == 5;
    for (int i = 0; ok && i < 5; i++) {
        ok = t[i] >= '0' && t[i] <= '9';
    }
    if (!ok) {
        lv_label_set_text(s_cap_msg, T("Servono 5 cifre"));
        return;
    }
    net_config_set_cap(t);
    show(V_MAIN);
    refresh_info();
    status(T("CAP salvato: premi Sincronizza"), GOOD);
}

static void build_cap(lv_obj_t *v)
{
    lv_obj_t *t = label(v, &pet_font_l, 0xffcd75, T("CAP"));
    lv_obj_align(t, LV_ALIGN_TOP_MID, 0, 24);
    lv_obj_t *h = label(v, &pet_font_s, DIM, T("Il meteo e' quello del tuo CAP"));
    lv_obj_align(h, LV_ALIGN_TOP_MID, 0, 66);
    s_cap_ta = text_area(v, 170, &pet_font_l);
    lv_textarea_set_accepted_chars(s_cap_ta, "0123456789");
    lv_textarea_set_max_length(s_cap_ta, 5);
    lv_obj_set_style_text_align(s_cap_ta, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(s_cap_ta, LV_ALIGN_TOP_MID, 0, 96);
    s_cap_msg = label(v, &pet_font_s, BAD, "");
    lv_obj_align(s_cap_msg, LV_ALIGN_TOP_MID, 0, 168);
    s_cap_kb = keyboard(v, s_cap_ta, LV_KEYBOARD_MODE_NUMBER, on_cap_kb);
}

// ---------- screen ----------

static void tick_cb(lv_timer_t *t)
{
    (void)t;
    pet_lock();
    const uint32_t seq = g_net.seq, wx = g_weather.seq;
    const uint8_t job = g_net.job;
    const bool ok = g_net.ok;
    char msg[sizeof(g_net.msg)];
    memcpy(msg, g_net.msg, sizeof(msg));
    pet_unlock();
    if (wx != s_seen_wx) {
        s_seen_wx = wx;
        refresh_info();
    }
    if (seq == s_seen) {
        return;
    }
    s_seen = seq;
    lv_label_set_text(s_sync_lbl, job == NET_SYNC ? T("Attendi...") : T("Sincronizza"));
    if (job == NET_SCAN || (job == NET_NONE && s_v == V_LIST)) {
        lv_label_set_text(s_list_msg, T(msg));
        if (job == NET_NONE) {
            fill_list();
        }
    } else {
        status(T(msg), job != NET_NONE ? INK : ok ? GOOD : BAD);
    }
    refresh_info();
}

static void build(void)
{
    s_scr = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(s_scr, lv_color_hex(BG), 0);
    lv_obj_set_style_bg_opa(s_scr, LV_OPA_COVER, 0);
    lv_obj_remove_flag(s_scr, LV_OBJ_FLAG_SCROLLABLE);
    for (int i = 0; i < V_COUNT; i++) {
        s_view[i] = lv_obj_create(s_scr);
        lv_obj_set_size(s_view[i], 410, 502);
        lv_obj_set_style_bg_opa(s_view[i], LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(s_view[i], 0, 0);
        lv_obj_set_style_pad_all(s_view[i], 0, 0);
        lv_obj_remove_flag(s_view[i], LV_OBJ_FLAG_SCROLLABLE);
    }
    build_main(s_view[V_MAIN]);
    build_list(s_view[V_LIST]);
    build_pass(s_view[V_PASS]);
    build_cap(s_view[V_CAP]);
}

void sync_app_open(void)
{
    if (!s_scr) {
        build();
    }
    show(V_MAIN);
    status("", DIM);
    s_seen = s_seen_wx = 0xffffffffu;
    refresh_info();
    pet_lock();
    const bool busy = g_net.job != NET_NONE;
    pet_unlock();
    if (!busy) {
        s_seen = g_net.seq;   // an old result is not shown again
    }
    lv_label_set_text(s_sync_lbl, busy ? T("Attendi...") : T("Sincronizza"));
    lv_screen_load(s_scr);
    if (!s_tick) {
        s_tick = lv_timer_create(tick_cb, 200, NULL);
    }
}

void sync_app_close(void)
{
    if (s_tick) {
        lv_timer_delete(s_tick);
        s_tick = NULL;
    }
    if (s_pass_ta) {
        lv_textarea_set_text(s_pass_ta, "");
    }
}

bool sync_app_back(void)
{
    switch (s_v) {
    case V_PASS: show(V_LIST); return true;
    case V_LIST:
    case V_CAP: show(V_MAIN); return true;
    default: return false;
    }
}

void sync_app_boot(void)
{
    if (s_v == V_MAIN) {
        start_sync();
    }
}

void sync_app_type(const char *text)
{
    lv_obj_t *ta = s_v == V_PASS ? s_pass_ta : s_v == V_CAP ? s_cap_ta : NULL;
    lv_obj_t *kb = s_v == V_PASS ? s_pass_kb : s_cap_kb;
    if (!ta) {
        return;
    }
    lv_textarea_set_text(ta, text);
    lv_obj_send_event(kb, LV_EVENT_READY, NULL);
}
