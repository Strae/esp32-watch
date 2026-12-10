// Watch shell (fork esp32-watch): the watch face (home), the Apps menu (icon grid; a swipe moves
// between the two) and the routing of BOOT, PWR,
// screen wake and keep-awake to the app on screen. Each app owns an LVGL screen; the shell
// loads it. Apps: Tamagochi (pet_ui.c), Labirinto (components/maze_game, hosted mode),
// Timer (pet_ui_timer.c), Meteo (pet_ui_sync.c: manual weather and clock sync), Studio
// (pet_ui_studio.c: web server for Paty's Image-o-Matic) and Galleria (pet_ui_gallery.c). The timer runs in the background: when it ends the shell wakes
// the screen and opens it. Runs in tools/uisim (the maze is a stub there).
#include <stdio.h>
#include <string.h>

#include "esp_heap_caps.h"
#include "fonts/pet_fonts.h"
#include "lvgl.h"
#include "maze_game.h"
#include "pet_gfx.h"
#include "pet_priv.h"

#define BG 0x1a1c2c
#define TILE 112
#define ICON_SCALE 6

typedef enum { APP_NONE = -1, APP_PET, APP_MAZE, APP_TIMER, APP_SYNC, APP_STUDIO, APP_GALLERY, APP_COUNT,
               APP_LANG = APP_COUNT } app_id_t;   // APP_LANG: not a tile, the button on Apps

static const struct {
    const char *name;
    int icon;          // pet_icon_t, or -1: drawn (clock), -2: sun and cloud (pet_ui_face.c), -3/-4: ART
    uint32_t color;
} APPS[APP_COUNT] = {
    [APP_PET] = {N_("Tamagochi"), ICON_HEART, 0x38b764},
    [APP_MAZE] = {N_("Labirinto"), ICON_GRID, 0x1f7a8c},
    [APP_TIMER] = {N_("Timer"), -1, 0xb13e53},
    [APP_SYNC] = {N_("Meteo"), -2, 0x3b5dc9},
    [APP_STUDIO] = {N_("Studio"), -3, 0x8a4fb3},
    [APP_GALLERY] = {N_("Galleria"), -4, 0xc0631f},
};

// 12x12 pixel icons for Studio (a palette) and Galleria (a picture). '.' is the tile colour.
static const char *const ART[2][12] = {
    {"............", "...wwwwww...", "..wwwwwwww..", ".wwrwwwwyww.", ".wwwwwwwwww.", ".wbwwwwwwww.",
     ".wwwwww..ww.", ".wwgwww..ww.", ".wwwwwwwwww.", "..wwwwwwww..", "...wwwwww...", "............"},
    {"............", ".wwwwwwwwww.", ".wccccccccw.", ".wcccccyycw.", ".wcccccyycw.", ".wccgcccccw.",
     ".wcgggccccw.", ".wgggggcgcw.", ".wggggggggw.", ".wggggggggw.", ".wwwwwwwwww.", "............"},
};

static void art_rgb565(int which, int scale, uint16_t bg, uint16_t *out)
{
    const int n = 12 * scale;
    for (int y = 0; y < 12; y++) {
        for (int x = 0; x < 12; x++) {
            uint16_t c = bg;
            switch (ART[which][y][x]) {
            case 'w': c = pet_rgb565(0xf4f4f4); break;
            case 'r': c = pet_rgb565(0xb13e53); break;
            case 'y': c = pet_rgb565(0xffcd75); break;
            case 'b': c = pet_rgb565(0x3b5dc9); break;
            case 'g': c = pet_rgb565(0x38b764); break;
            case 'c': c = pet_rgb565(0x73eff7); break;
            default: break;
            }
            for (int dy = 0; dy < scale; dy++) {
                for (int dx = 0; dx < scale; dx++) {
                    out[(y * scale + dy) * n + x * scale + dx] = c;
                }
            }
        }
    }
}

static lv_obj_t *s_apps_scr, *s_face_scr, *s_maze_scr, *s_chip;
static app_id_t s_app = APP_NONE;   // app on screen (APP_NONE: the face or the Apps menu)
static bool s_on_face;              // with APP_NONE: the face is shown (else the Apps menu)
static uint16_t *s_icon_px[APP_COUNT];
static lv_image_dsc_t s_icon_dsc[APP_COUNT];

static void show_apps(void);

// ---------- apps ----------

static void maze_exit(void) { show_apps(); }

static void app_open(app_id_t a)
{
    switch (a) {
    case APP_PET: pet_ui_open(); break;
    case APP_MAZE:
        if (!s_maze_scr) {
            s_maze_scr = lv_obj_create(NULL);
            lv_obj_set_size(s_maze_scr, 410, 502);
        }
        lv_screen_load(s_maze_scr);
        maze_game_open(s_maze_scr, maze_exit);
        break;
    case APP_TIMER: timer_app_open(); break;
    case APP_SYNC: sync_app_open(); break;
    case APP_STUDIO: studio_app_open(); break;
    case APP_GALLERY: gallery_app_open(); break;
    case APP_LANG: lang_app_open(); break;
    default: break;
    }
}

static void app_close(app_id_t a)
{
    switch (a) {
    case APP_PET: pet_ui_close(); break;
    case APP_MAZE: maze_game_close(); break;
    case APP_TIMER: timer_app_close(); break;
    case APP_SYNC: sync_app_close(); break;
    case APP_STUDIO: studio_app_close(); break;
    case APP_GALLERY: gallery_app_close(); break;
    default: break;
    }
}

static void open_app(app_id_t a)
{
    if (s_app == a) {
        return;
    }
    app_close(s_app);
    s_app = a;
    app_open(a);
}

static void show_apps(void)
{
    const bool from_face = s_app == APP_NONE && s_on_face;
    app_close(s_app);
    s_app = APP_NONE;
    s_on_face = false;
    pet_sound_off();
    if (from_face) {
        lv_screen_load_anim(s_apps_scr, LV_SCR_LOAD_ANIM_MOVE_LEFT, 200, 0, false);
    } else {
        lv_screen_load(s_apps_scr);
    }
}

static void show_face(void)
{
    const bool from_apps = s_app == APP_NONE && !s_on_face;
    app_close(s_app);
    s_app = APP_NONE;
    s_on_face = true;
    pet_sound_off();
    face_refresh();
    if (from_apps) {
        lv_screen_load_anim(s_face_scr, LV_SCR_LOAD_ANIM_MOVE_RIGHT, 200, 0, false);
    } else {
        lv_screen_load(s_face_scr);
    }
}

// Swipe: on the face, right-to-left opens Apps; on Apps, left-to-right goes back to the face.
static void on_gesture(lv_event_t *e)
{
    const lv_dir_t dir = lv_indev_get_gesture_dir(lv_indev_active());
    if (s_app != APP_NONE) {
        return;
    }
    if (s_on_face && dir == LV_DIR_LEFT) {
        show_apps();
    } else if (!s_on_face && dir == LV_DIR_RIGHT) {
        show_face();
    }
    (void)e;
}

// ---------- the Apps screen ----------

static void on_tile(lv_event_t *e) { open_app((app_id_t)(intptr_t)lv_event_get_user_data(e)); }
static void on_lang(lv_event_t *e) { (void)e; open_app(APP_LANG); }

static void chip_cb(lv_timer_t *t)
{
    (void)t;
    if (lv_screen_active() != s_apps_scr) {
        return;
    }
    if (timer_app_active()) {
        char b[40];
        timer_app_label(b, sizeof(b));
        lv_label_set_text(s_chip, b);
        lv_obj_remove_flag(s_chip, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(s_chip, LV_OBJ_FLAG_HIDDEN);
    }
}

static void icon_clock(lv_obj_t *tile, uint32_t color)
{
    lv_obj_t *arc = lv_arc_create(tile);
    lv_obj_set_size(arc, 64, 64);
    lv_obj_center(arc);
    lv_arc_set_rotation(arc, 270);
    lv_arc_set_bg_angles(arc, 0, 360);
    lv_arc_set_value(arc, 70);
    lv_obj_remove_style(arc, NULL, LV_PART_KNOB);
    lv_obj_remove_flag(arc, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_arc_width(arc, 9, LV_PART_MAIN);
    lv_obj_set_style_arc_width(arc, 9, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(arc, lv_color_darken(lv_color_hex(color), LV_OPA_40), LV_PART_MAIN);
    lv_obj_set_style_arc_color(arc, lv_color_hex(0xf4f4f4), LV_PART_INDICATOR);
    lv_obj_t *hand = lv_obj_create(tile);   // a short hand pointing up
    lv_obj_set_size(hand, 6, 22);
    lv_obj_align(hand, LV_ALIGN_CENTER, 0, -9);
    lv_obj_set_style_bg_color(hand, lv_color_hex(0xf4f4f4), 0);
    lv_obj_set_style_border_width(hand, 0, 0);
    lv_obj_set_style_radius(hand, 3, 0);
    lv_obj_remove_flag(hand, LV_OBJ_FLAG_CLICKABLE);
}

static void build_apps(void)
{
    s_apps_scr = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(s_apps_scr, lv_color_hex(BG), 0);
    lv_obj_set_style_bg_opa(s_apps_scr, LV_OPA_COVER, 0);
    lv_obj_remove_flag(s_apps_scr, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t *t = lv_label_create(s_apps_scr);
    lv_obj_set_style_text_font(t, &pet_font_l, 0);
    lv_obj_set_style_text_color(t, lv_color_hex(0xffcd75), 0);
    lv_label_set_text(t, T("Apps"));
    lv_obj_align(t, LV_ALIGN_TOP_MID, 0, 36);
    lv_obj_t *lang = lv_button_create(s_apps_scr);   // the language: code of the file, "--" = source texts
    lv_obj_set_size(lang, 64, 40);
    lv_obj_set_pos(lang, 300, 32);
    lv_obj_set_style_bg_color(lang, lv_color_hex(0x262b44), 0);
    lv_obj_set_style_radius(lang, 12, 0);
    lv_obj_set_style_shadow_width(lang, 0, 0);
    lv_obj_add_event_cb(lang, on_lang, LV_EVENT_CLICKED, NULL);
    lv_obj_t *ll = lv_label_create(lang);
    lv_obj_set_style_text_font(ll, &pet_font_s, 0);
    lv_obj_set_style_text_color(ll, lv_color_hex(0x94b0c2), 0);
    {
        char code[8];
        const char *c = i18n_current();
        size_t k = 0;
        for (; c[k] && k < 3; k++) {
            code[k] = (char)(c[k] >= 'a' && c[k] <= 'z' ? c[k] - 32 : c[k]);
        }
        code[k] = 0;
        lv_label_set_text(ll, k ? code : "--");
    }
    lv_obj_center(ll);
    s_chip = lv_label_create(s_apps_scr);   // a running timer, under the title
    lv_obj_set_style_text_font(s_chip, &pet_font_s, 0);
    lv_obj_set_style_text_color(s_chip, lv_color_hex(0xef7d57), 0);
    lv_obj_align(s_chip, LV_ALIGN_TOP_MID, 0, 74);
    lv_obj_add_flag(s_chip, LV_OBJ_FLAG_HIDDEN);

    for (int i = 0; i < APP_COUNT; i++) {   // 3 columns, inside the rounded corners
        const int col = i % 3, row = i / 3;
        lv_obj_t *b = lv_button_create(s_apps_scr);
        lv_obj_set_size(b, TILE, TILE);
        lv_obj_set_pos(b, 205 - TILE * 3 / 2 - 12 + col * (TILE + 12), 110 + row * (TILE + 52));
        lv_obj_set_style_bg_color(b, lv_color_hex(APPS[i].color), 0);
        lv_obj_set_style_bg_color(b, lv_color_darken(lv_color_hex(APPS[i].color), LV_OPA_30), LV_STATE_PRESSED);
        lv_obj_set_style_radius(b, 28, 0);
        lv_obj_set_style_shadow_width(b, 0, 0);
        lv_obj_set_style_border_width(b, 0, 0);
        lv_obj_remove_flag(b, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_event_cb(b, on_tile, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        lv_obj_add_flag(b, LV_OBJ_FLAG_GESTURE_BUBBLE);   // a swipe that starts on a tile still swipes
        if (APPS[i].icon != -1) {
            const int n = (APPS[i].icon >= 0 ? PET_ICON : 12) * ICON_SCALE;
            s_icon_px[i] = heap_caps_malloc((size_t)n * n * 2, MALLOC_CAP_SPIRAM);
            if (s_icon_px[i]) {
                if (APPS[i].icon >= 0) {
                    pet_icon_rgb565((pet_icon_t)APPS[i].icon, ICON_SCALE, pet_rgb565(APPS[i].color), s_icon_px[i]);
                } else if (APPS[i].icon == -2) {
                    face_icon_rgb565(ICON_SCALE, pet_rgb565(APPS[i].color), s_icon_px[i]);
                } else {
                    art_rgb565(-3 - APPS[i].icon, ICON_SCALE, pet_rgb565(APPS[i].color), s_icon_px[i]);
                }
                s_icon_dsc[i] = (lv_image_dsc_t){.header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_RGB565,
                                                            .w = (uint32_t)n, .h = (uint32_t)n, .stride = (uint32_t)n * 2},
                                                 .data_size = (uint32_t)n * n * 2, .data = (const uint8_t *)s_icon_px[i]};
                lv_obj_t *im = lv_image_create(b);
                lv_image_set_src(im, &s_icon_dsc[i]);
                lv_obj_center(im);
                lv_obj_remove_flag(im, LV_OBJ_FLAG_CLICKABLE);
            }
        } else {
            icon_clock(b, APPS[i].color);
        }
        lv_obj_t *l = lv_label_create(s_apps_scr);
        lv_obj_set_style_text_font(l, &pet_font_m, 0);
        lv_obj_set_style_text_color(l, lv_color_hex(0xf4f4f4), 0);
        lv_label_set_text(l, T(APPS[i].name));
        lv_obj_align_to(l, b, LV_ALIGN_OUT_BOTTOM_MID, 0, 8);
    }
    lv_timer_create(chip_cb, 500, NULL);
    lv_obj_add_event_cb(s_apps_scr, on_gesture, LV_EVENT_GESTURE, NULL);
}

// ---------- entry points (pet_priv.h) ----------

void shell_init(void)
{
    // One font for everything (Cantarell, fonts/pet_fonts.h): also for widgets that set none.
    lv_display_t *d = lv_display_get_default();
    lv_display_set_theme(d, lv_theme_default_init(d, lv_palette_main(LV_PALETTE_BLUE), lv_palette_main(LV_PALETTE_RED),
                                                  LV_THEME_DEFAULT_DARK, &pet_font_m));
    pet_ui_init();   // the pet's screen and buffers, built once at boot as upstream did
    build_apps();
    s_face_scr = face_build();
    lv_obj_add_event_cb(s_face_scr, on_gesture, LV_EVENT_GESTURE, NULL);
    show_face();
}

void shell_show_apps(void) { show_apps(); }
void shell_show_face(void) { show_face(); }

void shell_open(int app)
{
    if (app >= 0 && app < APP_COUNT) {
        open_app((app_id_t)app);
    }
}

bool shell_back(void)
{
    bool handled = false;
    switch (s_app) {
    case APP_NONE:
        if (s_on_face) {
            return false;   // the face is the root: the firmware turns the screen off (or exits to the launcher)
        }
        show_face();
        return true;
    case APP_PET: handled = pet_ui_back(); break;
    case APP_MAZE: handled = maze_game_back(); break;
    case APP_TIMER: handled = timer_app_back(); break;
    case APP_SYNC: handled = sync_app_back(); break;
    case APP_GALLERY: handled = gallery_app_back(); break;
    default: break;
    }
    if (!handled) {
        show_apps();
    }
    return true;
}

void shell_boot(void)
{
    switch (s_app) {
    case APP_NONE:
        if (timer_app_ringing()) {
            open_app(APP_TIMER);
        } else if (s_on_face) {
            show_apps();
        } else {
            open_app(APP_PET);
        }
        break;
    case APP_PET: pet_ui_boot_action(); break;
    case APP_MAZE: maze_game_boot(); break;
    case APP_TIMER: timer_app_boot(); break;
    case APP_SYNC: sync_app_boot(); break;
    default: break;
    }
}

void shell_wake(void)
{
    if (s_app == APP_NONE && s_on_face) {
        face_refresh();
    } else if (s_app == APP_PET) {
        pet_ui_wake();
    } else if (s_app == APP_MAZE) {
        maze_game_close();   // pause a game that was running when the screen went off
    }
}

bool shell_busy(void)
{
    return timer_app_ringing() || (s_app == APP_MAZE && maze_game_busy()) || (s_app == APP_STUDIO && studio_app_busy());
}

void shell_poll(void)
{
    if (timer_app_poll()) {
        open_app(APP_TIMER);
        lv_display_trigger_activity(NULL);
    }
}

uint32_t shell_sleep_timeout_ms(void)
{
    const uint32_t left = timer_app_left_ms();
    return left ? left + 50 : 0;   // wake just after the end; 0 = no timeout
}
