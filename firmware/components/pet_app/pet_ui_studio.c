// Studio app (fork esp32-watch): while it is open the watch joins the Wi-Fi saved in Meteo and
// runs a web server (NET_SERVE, pet_weather.c and pet_media.c). The screen shows the address
// to open from a phone or PC on the same network: there Paty's Image-o-Matic (from the
// microSD) edits an image and "Send to frame" saves it as a JPEG in /sdcard/upload, ready
// for Galleria. Closing the app (PWR) stops the server and turns the Wi-Fi off; after 10
// minutes without requests it stops by itself. The screen stays on while it serves.
// Runs in tools/uisim, which fakes the job (`net ok`, `upload NAME`).
#include <stdio.h>
#include <string.h>

#include "fonts/pet_fonts.h"
#include "lvgl.h"
#include "pet_priv.h"

#define BG 0x1a1c2c
#define INK 0xf4f4f4
#define DIM 0x94b0c2
#define GOOD 0x38b764
#define BAD 0xef7d57
#define GOLD 0xffcd75
#define VIOLET 0x8a4fb3

static lv_obj_t *s_scr, *s_status, *s_url, *s_hint, *s_warn, *s_count, *s_btn, *s_btn_lbl;
static lv_timer_t *s_tick;
static bool s_want, s_started;   // the app is open / NET_SERVE was requested
static uint32_t s_seen = 0xffffffffu, s_seen_media = 0xffffffffu;

static lv_obj_t *label(lv_obj_t *parent, const lv_font_t *font, uint32_t color, int y, const char *text)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_width(l, 350);
    lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
    lv_label_set_text(l, text);
    lv_obj_align(l, LV_ALIGN_TOP_MID, 0, y);
    return l;
}

static void on_btn(lv_event_t *e)
{
    (void)e;
    pet_lock();
    const bool serving = g_net.job == NET_SERVE;
    pet_unlock();
    if (serving) {
        shell_open(5);   // Galleria (closing Studio stops the server)
    } else {
        s_started = false;   // tick_cb starts it again
        s_seen = 0xffffffffu;
    }
}

static void tick_cb(lv_timer_t *t)
{
    (void)t;
    pet_lock();
    const uint8_t job = g_net.job;
    const uint32_t seq = g_net.seq, mseq = g_media.seq;
    const bool serving = g_net.serving, ok = g_net.ok;
    char msg[sizeof(g_net.msg)], url[sizeof(g_net.url)], last[MEDIA_NAME];
    memcpy(msg, g_net.msg, sizeof(msg));
    memcpy(url, g_net.url, sizeof(url));
    memcpy(last, g_media.last_upload, sizeof(last));
    const uint32_t uploads = g_media.uploads;
    const bool www = g_media.studio_on_card;
    pet_unlock();

    if (s_want && !s_started && job == NET_NONE) {
        s_started = net_request(NET_SERVE);
        return;   // the next tick shows it
    }
    if (seq != s_seen) {
        s_seen = seq;
        const bool running = s_started && job == NET_SERVE;
        lv_label_set_text(s_status, msg[0] ? T(msg) : running ? T("Avvio...") : "");
        lv_obj_set_style_text_color(s_status, lv_color_hex(serving ? GOOD : running ? INK : ok ? DIM : BAD), 0);
        lv_label_set_text(s_url, serving ? url : "");
        if (serving) {
            lv_label_set_text(s_hint, T("Apri questo indirizzo dal telefono o dal PC, sulla stessa rete Wi-Fi. Nello Studio premi \"Send to frame\": l'immagine va in Galleria."));
        } else if (running) {
            lv_label_set_text(s_hint, "");
        } else {
            lv_label_set_text(s_hint, T("Server spento. Il Wi-Fi si sceglie nell'app Meteo."));
        }
        lv_label_set_text(s_btn_lbl, running ? T("Galleria") : T("Riavvia server"));
        s_seen_media = 0xffffffffu;   // the warning depends on serving too
    }
    if (mseq != s_seen_media) {
        s_seen_media = mseq;
        lv_label_set_text(s_warn, serving && !www ? T("Studio non trovato sulla microSD (cartella www): c'e' una pagina semplice per le foto")
                                                  : "");
        char b[96];
        if (uploads) {
            snprintf(b, sizeof(b), T("Ricevute: %u\nultima: %s"), (unsigned)uploads, last);
        } else {
            b[0] = 0;
        }
        lv_label_set_text(s_count, b);
    }
}

static void build(void)
{
    s_scr = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(s_scr, lv_color_hex(BG), 0);
    lv_obj_set_style_bg_opa(s_scr, LV_OPA_COVER, 0);
    lv_obj_remove_flag(s_scr, LV_OBJ_FLAG_SCROLLABLE);
    label(s_scr, &pet_font_l, GOLD, 36, T("Studio"));
    s_status = label(s_scr, &pet_font_m, INK, 92, "");
    s_url = label(s_scr, &pet_font_l, INK, 136, "");
    s_hint = label(s_scr, &pet_font_s, DIM, 196, "");
    s_warn = label(s_scr, &pet_font_s, BAD, 280, "");
    s_count = label(s_scr, &pet_font_m, GOOD, 330, "");

    s_btn = lv_button_create(s_scr);
    lv_obj_set_size(s_btn, 240, 64);
    lv_obj_align(s_btn, LV_ALIGN_BOTTOM_MID, 0, -40);
    lv_obj_set_style_bg_color(s_btn, lv_color_hex(VIOLET), 0);
    lv_obj_set_style_bg_color(s_btn, lv_color_darken(lv_color_hex(VIOLET), LV_OPA_30), LV_STATE_PRESSED);
    lv_obj_set_style_radius(s_btn, 18, 0);
    lv_obj_set_style_shadow_width(s_btn, 0, 0);
    lv_obj_add_event_cb(s_btn, on_btn, LV_EVENT_CLICKED, NULL);
    s_btn_lbl = lv_label_create(s_btn);
    lv_obj_set_style_text_font(s_btn_lbl, &pet_font_m, 0);
    lv_obj_set_style_text_color(s_btn_lbl, lv_color_hex(INK), 0);
    lv_obj_center(s_btn_lbl);
}

void studio_app_open(void)
{
    if (!s_scr) {
        build();
    }
    s_want = true;
    s_started = false;
    s_seen = s_seen_media = 0xffffffffu;
    lv_label_set_text(s_status, "");
    lv_label_set_text(s_url, "");
    lv_label_set_text(s_hint, "");
    lv_label_set_text(s_btn_lbl, T("Galleria"));
    lv_screen_load(s_scr);
    if (!s_tick) {
        s_tick = lv_timer_create(tick_cb, 250, NULL);
    }
    tick_cb(NULL);
}

void studio_app_close(void)
{
    if (s_tick) {
        lv_timer_delete(s_tick);
        s_tick = NULL;
    }
    if (s_want && s_started) {
        net_serve_stop();
    }
    s_want = s_started = false;
}

bool studio_app_busy(void)
{
    if (!s_want) {
        return false;
    }
    pet_lock();
    const bool busy = g_net.job == NET_SERVE;
    pet_unlock();
    return busy;
}
