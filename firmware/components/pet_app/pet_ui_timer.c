// Timer app (fork esp32-watch, Project.md "Pomodoro e timer rapidi"): a Pomodoro cycle
// (25 min focus, 5 min break, a 15 min break every 4 focus rounds) and quick timers.
// The countdown runs on the monotonic clock in the background, whichever app is shown;
// at the end the shell wakes the screen, opens this app and it rings (pet_audio).
// Italian texts, plain ASCII (the pixel fonts have Spanish accents only). Runs in tools/uisim.
#include <stdio.h>
#include <string.h>

#include "fonts/pet_fonts.h"
#include "lvgl.h"
#include "pet_priv.h"

#define BG 0x1a1c2c
#define INK 0x1a1c2c
#define TOMATO 0xb13e53
#define BLUE 0x3b5dc9
#define GREEN 0x38b764
#define GREY 0x566c86
#define TEXT 0xf4f4f4
#define DIM 0x94b0c2
#define MIN_MS 60000u
#define TM_FOCUS_MIN 25
#define TM_SHORT_MIN 5
#define TM_LONG_MIN 15
#define ROUNDS 4
#define RING_EVERY_MS 2000u
#define RING_SOUND_MS 60000u   // keeps ringing (screen on) but goes quiet after a minute

typedef enum { TM_IDLE, TM_RUN, TM_PAUSE, TM_RING } tm_state_t;
typedef enum { PH_QUICK, PH_FOCUS, PH_SHORT, PH_LONG } tm_phase_t;

static struct {
    tm_state_t st;
    tm_phase_t ph;
    uint8_t round;       // 1..ROUNDS during a Pomodoro
    uint32_t total_ms;   // length of the current countdown
    uint32_t end_ms;     // pet_mono_ms() deadline while running
    uint32_t left_ms;    // remaining while paused
    uint32_t ring_start, ring_last;
} s_tm;

static lv_obj_t *s_scr, *s_time, *s_arc, *s_pause_lbl;
static lv_timer_t *s_tick;
static tm_state_t s_drawn = (tm_state_t)-1;

static const uint8_t QUICK_MIN[6] = {1, 3, 5, 10, 15, 30};

// ---------- countdown (no LVGL) ----------

static uint32_t left_now(uint32_t now)
{
    switch (s_tm.st) {
    case TM_RUN: return (int32_t)(s_tm.end_ms - now) > 0 ? s_tm.end_ms - now : 0;
    case TM_PAUSE: return s_tm.left_ms;
    default: return 0;
    }
}

static void start(tm_phase_t ph, uint32_t minutes)
{
    s_tm.ph = ph;
    s_tm.total_ms = minutes * MIN_MS;
    s_tm.end_ms = pet_mono_ms() + s_tm.total_ms;
    s_tm.st = TM_RUN;
}

static uint32_t phase_min(tm_phase_t ph) { return ph == PH_FOCUS ? TM_FOCUS_MIN : ph == PH_SHORT ? TM_SHORT_MIN : TM_LONG_MIN; }

// After a Pomodoro phase rings: what comes next.
static tm_phase_t next_phase(void)
{
    if (s_tm.ph == PH_FOCUS) {
        return s_tm.round >= ROUNDS ? PH_LONG : PH_SHORT;
    }
    return PH_FOCUS;
}

static void start_next(void)
{
    const tm_phase_t n = next_phase();
    if (n == PH_FOCUS) {
        s_tm.round = s_tm.ph == PH_LONG ? 1 : (uint8_t)(s_tm.round + 1);
    }
    start(n, phase_min(n));
}

bool timer_app_active(void) { return s_tm.st != TM_IDLE; }
bool timer_app_ringing(void) { return s_tm.st == TM_RING; }

uint32_t timer_app_left_ms(void) { return s_tm.st == TM_RUN ? left_now(pet_mono_ms()) : 0; }

void timer_app_label(char *b, size_t n)
{
    const uint32_t s = (left_now(pet_mono_ms()) + 999) / 1000;
    if (s_tm.st == TM_RING) {
        snprintf(b, n, T("Timer: tempo scaduto"));
    } else {
        snprintf(b, n, "%s %02u:%02u%s", s_tm.ph == PH_QUICK ? T("Timer") : s_tm.ph == PH_FOCUS ? T("Pomodoro") : T("Pausa"),
                 (unsigned)(s / 60), (unsigned)(s % 60), s_tm.st == TM_PAUSE ? T(" (pausa)") : "");
    }
}

// Called often (system_task, LVGL lock held). True once, when a countdown has just ended.
bool timer_app_poll(void)
{
    const uint32_t now = pet_mono_ms();
    if (s_tm.st == TM_RUN && left_now(now) == 0) {
        s_tm.st = TM_RING;
        s_tm.ring_start = s_tm.ring_last = now;
        pet_sound_alarm(SND_WISH_DONE);   // even with the pet's sound off
        return true;
    }
    if (s_tm.st == TM_RING && now - s_tm.ring_start < RING_SOUND_MS && now - s_tm.ring_last >= RING_EVERY_MS) {
        s_tm.ring_last = now;
        pet_sound_alarm(SND_WISH_DONE);   // even with the pet's sound off
    }
    return false;
}

// ---------- screen ----------

static lv_obj_t *label(lv_obj_t *parent, const lv_font_t *font, uint32_t color, const char *text)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(l, text);
    return l;
}

static lv_obj_t *button(lv_obj_t *parent, const char *text, int w, int h, uint32_t color, lv_event_cb_t cb, int id)
{
    lv_obj_t *b = lv_button_create(parent);
    lv_obj_set_size(b, w, h);
    lv_obj_set_style_bg_color(b, lv_color_hex(color), 0);
    lv_obj_set_style_bg_color(b, lv_color_darken(lv_color_hex(color), LV_OPA_30), LV_STATE_PRESSED);
    lv_obj_set_style_border_color(b, lv_color_hex(INK), 0);
    lv_obj_set_style_border_width(b, 3, 0);
    lv_obj_set_style_radius(b, 14, 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_remove_flag(b, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, (void *)(intptr_t)id);
    lv_obj_t *l = label(b, &pet_font_m, TEXT, text);
    lv_obj_center(l);
    return b;
}

static const char *phase_name(char *b, size_t n)
{
    switch (s_tm.ph) {
    case PH_FOCUS: snprintf(b, n, T("Concentrazione %u/%u"), s_tm.round, ROUNDS); break;
    case PH_SHORT: snprintf(b, n, T("Pausa breve")); break;
    case PH_LONG: snprintf(b, n, T("Pausa lunga")); break;
    default: snprintf(b, n, T("Timer %u min"), (unsigned)(s_tm.total_ms / MIN_MS)); break;
    }
    return b;
}

static void build(void);

enum { ID_POMODORO = 100, ID_PAUSE, ID_STOP, ID_NEXT, ID_OK, ID_SKIP };

static void on_click(lv_event_t *e)
{
    const int id = (int)(intptr_t)lv_event_get_user_data(e);
    if (id < 6) {
        start(PH_QUICK, QUICK_MIN[id]);
    } else if (id == ID_POMODORO) {
        s_tm.round = 1;
        start(PH_FOCUS, TM_FOCUS_MIN);
    } else if (id == ID_PAUSE) {
        if (s_tm.st == TM_RUN) {
            s_tm.left_ms = left_now(pet_mono_ms());
            s_tm.st = TM_PAUSE;
        } else if (s_tm.st == TM_PAUSE) {
            s_tm.end_ms = pet_mono_ms() + s_tm.left_ms;
            s_tm.st = TM_RUN;
        }
    } else if (id == ID_STOP || id == ID_OK) {
        s_tm.st = TM_IDLE;
    } else if (id == ID_NEXT) {
        start_next();
    } else if (id == ID_SKIP) {   // Pomodoro: end this phase now
        s_tm.st = TM_RUN;
        s_tm.end_ms = pet_mono_ms();
        timer_app_poll();
    }
    build();
}

static void refresh(void)
{
    if (!s_scr) {
        return;
    }
    if (s_tm.st != s_drawn) {
        build();
        return;
    }
    if (s_time && (s_tm.st == TM_RUN || s_tm.st == TM_PAUSE)) {
        const uint32_t left = left_now(pet_mono_ms());
        const uint32_t s = (left + 999) / 1000;
        char b[16];
        snprintf(b, sizeof(b), "%02u:%02u", (unsigned)(s / 60), (unsigned)(s % 60));
        lv_label_set_text(s_time, b);
        lv_arc_set_value(s_arc, s_tm.total_ms ? (int32_t)((uint64_t)left * 1000 / s_tm.total_ms) : 0);
        lv_label_set_text(s_pause_lbl, s_tm.st == TM_PAUSE ? T("Riprendi") : T("Pausa"));
    }
}

static void tick_cb(lv_timer_t *t)
{
    (void)t;
    refresh();
}

static void build(void)
{
    lv_obj_clean(s_scr);
    s_time = s_arc = s_pause_lbl = NULL;
    s_drawn = s_tm.st;
    char b[40];
    if (s_tm.st == TM_IDLE) {
        lv_obj_t *t = label(s_scr, &pet_font_l, 0xffcd75, T("Timer"));
        lv_obj_align(t, LV_ALIGN_TOP_MID, 0, 40);
        lv_obj_t *p = button(s_scr, T("Pomodoro 25 / 5"), 300, 64, TOMATO, on_click, ID_POMODORO);
        lv_obj_align(p, LV_ALIGN_TOP_MID, 0, 92);
        lv_obj_t *h = label(s_scr, &pet_font_s, DIM, T("4 sessioni, poi pausa lunga 15 min"));
        lv_obj_align(h, LV_ALIGN_TOP_MID, 0, 162);
        lv_obj_t *q = label(s_scr, &pet_font_m, TEXT, T("Timer rapidi"));
        lv_obj_align(q, LV_ALIGN_TOP_MID, 0, 204);
        for (int i = 0; i < 6; i++) {
            snprintf(b, sizeof(b), T("%u min"), QUICK_MIN[i]);
            lv_obj_t *k = button(s_scr, b, 104, 60, BLUE, on_click, i);
            lv_obj_set_pos(k, 205 - 52 - 112 + (i % 3) * 112, 240 + (i / 3) * 70);
        }
        lv_obj_t *n = label(s_scr, &pet_font_s, DIM, T("Continua anche fuori dall'app"));
        lv_obj_align(n, LV_ALIGN_TOP_MID, 0, 392);
        return;
    }
    if (s_tm.st == TM_RING) {
        lv_obj_t *t = label(s_scr, &pet_font_l, 0xffcd75, T("Tempo scaduto!"));
        lv_obj_align(t, LV_ALIGN_TOP_MID, 0, 120);
        lv_obj_t *w = label(s_scr, &pet_font_m, TEXT, phase_name(b, sizeof(b)));
        lv_obj_align(w, LV_ALIGN_TOP_MID, 0, 170);
        if (s_tm.ph == PH_QUICK) {
            lv_obj_t *ok = button(s_scr, T("OK"), 180, 60, GREEN, on_click, ID_OK);
            lv_obj_align(ok, LV_ALIGN_TOP_MID, 0, 260);
        } else {
            const tm_phase_t n = next_phase();
            snprintf(b, sizeof(b), T("Avvia %s %u min"), n == PH_FOCUS ? T("lavoro") : T("pausa"), (unsigned)phase_min(n));
            lv_obj_t *nx = button(s_scr, b, 300, 60, n == PH_FOCUS ? TOMATO : GREEN, on_click, ID_NEXT);
            lv_obj_align(nx, LV_ALIGN_TOP_MID, 0, 240);
            lv_obj_t *st = button(s_scr, T("Stop"), 140, 52, GREY, on_click, ID_STOP);
            lv_obj_align(st, LV_ALIGN_TOP_MID, 0, 316);
        }
        return;
    }
    // running or paused
    lv_obj_t *t = label(s_scr, &pet_font_m, s_tm.ph == PH_FOCUS ? 0xef7d57 : s_tm.ph == PH_QUICK ? 0x73eff7 : 0xa7f070,
                        phase_name(b, sizeof(b)));
    lv_obj_align(t, LV_ALIGN_TOP_MID, 0, 44);
    s_arc = lv_arc_create(s_scr);
    lv_obj_set_size(s_arc, 270, 270);
    lv_obj_align(s_arc, LV_ALIGN_TOP_MID, 0, 84);
    lv_arc_set_rotation(s_arc, 270);
    lv_arc_set_bg_angles(s_arc, 0, 360);
    lv_arc_set_range(s_arc, 0, 1000);
    lv_obj_remove_style(s_arc, NULL, LV_PART_KNOB);
    lv_obj_remove_flag(s_arc, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_arc_width(s_arc, 16, LV_PART_MAIN);
    lv_obj_set_style_arc_width(s_arc, 16, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(s_arc, lv_color_hex(0x333c57), LV_PART_MAIN);
    lv_obj_set_style_arc_color(s_arc, lv_color_hex(s_tm.ph == PH_FOCUS ? TOMATO : s_tm.ph == PH_QUICK ? BLUE : GREEN),
                               LV_PART_INDICATOR);
    s_time = label(s_arc, &pet_font_clock, TEXT, "");
    lv_obj_center(s_time);
    // one row inside the rounded bottom corners
    const bool pomo = s_tm.ph != PH_QUICK;
    lv_obj_t *pb = button(s_scr, "", pomo ? 130 : 150, 54, BLUE, on_click, ID_PAUSE);
    lv_obj_align(pb, LV_ALIGN_TOP_MID, pomo ? -122 : -80, 380);
    s_pause_lbl = lv_obj_get_child(pb, 0);
    lv_obj_t *sb = button(s_scr, T("Stop"), pomo ? 104 : 120, 54, GREY, on_click, ID_STOP);
    lv_obj_align(sb, LV_ALIGN_TOP_MID, pomo ? 0 : 80, 380);
    if (pomo) {
        lv_obj_t *sk = button(s_scr, T("Salta"), 104, 54, GREY, on_click, ID_SKIP);
        lv_obj_align(sk, LV_ALIGN_TOP_MID, 122, 380);
    }
    refresh();
}

void timer_app_open(void)
{
    if (!s_scr) {
        s_scr = lv_obj_create(NULL);
        lv_obj_set_style_bg_color(s_scr, lv_color_hex(BG), 0);
        lv_obj_set_style_bg_opa(s_scr, LV_OPA_COVER, 0);
        lv_obj_remove_flag(s_scr, LV_OBJ_FLAG_SCROLLABLE);
    }
    s_drawn = (tm_state_t)-1;
    build();
    lv_screen_load(s_scr);
    if (!s_tick) {
        s_tick = lv_timer_create(tick_cb, 250, NULL);
    }
}

void timer_app_close(void)
{
    if (s_tick) {
        lv_timer_delete(s_tick);
        s_tick = NULL;
    }
}

// PWR: from the ring, silence it (same as OK / Stop); otherwise back to Apps (the timer keeps going).
bool timer_app_back(void)
{
    if (s_tm.st == TM_RING) {
        s_tm.st = TM_IDLE;
        build();
        return true;
    }
    return false;
}

// BOOT: the main action of the view (start the next phase, OK, pause/resume, Pomodoro).
void timer_app_boot(void)
{
    switch (s_tm.st) {
    case TM_RING:
        if (s_tm.ph == PH_QUICK) {
            s_tm.st = TM_IDLE;
        } else {
            start_next();
        }
        break;
    case TM_RUN:
        s_tm.left_ms = left_now(pet_mono_ms());
        s_tm.st = TM_PAUSE;
        break;
    case TM_PAUSE:
        s_tm.end_ms = pet_mono_ms() + s_tm.left_ms;
        s_tm.st = TM_RUN;
        break;
    default:
        s_tm.round = 1;
        start(PH_FOCUS, TM_FOCUS_MIN);
        break;
    }
    build();
}
