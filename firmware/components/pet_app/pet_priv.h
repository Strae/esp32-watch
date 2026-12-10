#pragma once

// Shared state and entry points between the pet_app modules (not a public API).
// tools/uisim implements the same functions on the PC, so pet_ui*.c runs unchanged there.

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "lvgl.h"
#include "pet_i18n.h"   // fork: T() on every UI text
#include "pet_core.h"
#include "pet_sound.h"

// The game state. Every access goes through pet_lock()/pet_unlock(). Lock order: the LVGL
// lock (bsp_display_lock) may be held when taking this one, never the other way round.
extern pet_state_t g_pet;
void pet_lock(void);
void pet_unlock(void);

int64_t pet_now_s(void);   // game clock (fork: pet_clock, UTC; pet_local_s for the hour shown), sped up in test mode
uint32_t pet_mono_ms(void);
void pet_mark_dirty(void); // ask for a save (rate-limited by system_task)
void pet_save_soon(void);  // fork: save on the next system_task loop (critical, death, grace, new egg)
void pet_reset_game(void); // new pet, saved at once

// Test mode (Ajustes): the game clock runs `mul` times faster (1, 10 or 60) until reboot,
// and can jump forward. Scans keep their real-time pace.
int pet_time_speed(void);
void pet_set_time_speed(int mul);
void pet_skip_time(int64_t secs);

// True when the app was started from the launcher (PWR at the root returns there).
bool pet_in_launcher(void);

// Battery, refreshed by system_task (percent < 0: unknown).
extern volatile int g_batt_pct;
extern volatile bool g_usb;
extern volatile bool g_batt_charging;   // fork: the charger is charging the battery (watch face)

// pet_audio.c (tools/uisim: SDL). Callable from any task; never blocks. While muted or at
// volume 0 new sounds are dropped (a sound already playing finishes).
void pet_audio_init(void);
void pet_sound(snd_id_t id);
void pet_sound_pitch(snd_id_t id, int semitones);
void pet_sound_volume(int level);                              // 0..PET_VOL_MAX
void pet_sound_mute(bool mute);                                // night or asleep
void pet_sound_species(int stage, int branch, uint32_t seed);  // the creature's voice
void pet_sound_alarm(snd_id_t id);   // fork: Timer alarm, audible even at volume 0 or muted
void pet_sound_off(void);   // before the screen turns off: stop and power the amplifier down

// pet_ui.c
void pet_ui_init(void);          // LVGL lock held
void pet_ui_wake(void);          // LVGL lock held; the screen has just turned on
void pet_ui_tick(void);          // ui_task, LVGL lock NOT held: step, render, swap
bool pet_ui_back(void);          // LVGL lock held; true when a panel was closed
void pet_ui_boot_action(void);   // LVGL lock held; BOOT short press
// fork: the pet is one app of the shell. pet_ui_back() returns false at the pet's root.
void pet_ui_open(void);          // LVGL lock held: load the pet's screen
void pet_ui_close(void);         // LVGL lock held: leaving the pet (panels and games closed)

// pet_ui_shell.c (fork): the Apps menu and the routing to the app on screen. LVGL lock held.
void shell_init(void);           // builds the pet (pet_ui_init) and the menu, shows the menu
void shell_show_apps(void);
void shell_open(int app);        // 0 Tamagochi, 1 Labirinto, 2 Timer, 3 Meteo, 4 Studio, 5 Galleria
bool shell_back(void);           // PWR; false only on the Apps menu (screen off / launcher)
void shell_boot(void);           // BOOT
void shell_wake(void);           // the screen has just turned on
bool shell_busy(void);           // keep the screen on (maze game, timer ringing)
void shell_poll(void);           // often, from system_task: a timer that ends opens the Timer app
uint32_t shell_sleep_timeout_ms(void);   // wake the screen after this (0 = no timeout); no lock needed

// fork: the watch face (pet_ui_face.c) and the weather (pet_weather.c, Open-Meteo)
typedef enum { WEATHER_NEVER, WEATHER_NO_CONFIG, WEATHER_OK, WEATHER_ERROR } weather_status_t;
typedef struct {
    bool valid;               // there is data (maybe old); kept in NVS across reboots
    bool is_day;
    uint8_t code;             // WMO weather_code
    uint8_t status;           // weather_status_t of the last attempt
    int16_t temp10;           // temperature in tenths of a degree C
    int64_t updated_local_s;  // when it was fetched, local seconds (as time())
    uint32_t seq;             // bumped on every change, for the UI
    char place[24];
} face_weather_t;
extern face_weather_t g_weather;   // under pet_lock()

// fork: the Meteo app's network jobs, run by radio_task (pet_weather.c; tools/uisim fakes them).
// Nothing connects on its own: only "Sincronizza" (weather + clock) and the network list.
typedef enum { NET_NONE, NET_SCAN, NET_SYNC, NET_SERVE } net_job_t;
#define NET_MAX_APS 12
typedef struct {
    char ssid[33];
    int8_t rssi;
    bool open;   // no password
} net_ap_t;
typedef struct {
    uint8_t job;        // net_job_t waiting or running (NET_NONE: idle)
    bool ok;            // result of the last finished job
    uint32_t seq;       // bumped on every change, for the UI
    char msg[64];       // progress or result, shown by the app
    uint8_t n_aps;      // NET_SCAN result, strongest first
    net_ap_t aps[NET_MAX_APS];
    bool serving;       // NET_SERVE: connected and the web server is up
    char url[40];       // NET_SERVE: "http://192.168.1.23"
} net_state_t;
extern net_state_t g_net;   // under pet_lock()
typedef struct {
    char ssid[33];
    char pass[65];
    char cap[6];        // Italian postcode, 5 digits
    char place[24];     // from the CAP lookup (empty until the first sync)
    char lat[16], lon[16];
} net_config_t;
bool net_request(net_job_t job);            // false while another job runs
void net_config_get(net_config_t *c);
void net_config_set_wifi(const char *ssid, const char *pass);
void net_config_set_cap(const char *cap);   // the place is looked up at the next sync
void net_serve_stop(void);                  // ends NET_SERVE (server off, Wi-Fi off)

// fork: microSD media (pet_media.c; tools/uisim fakes it): uploads in /sdcard/upload, the
// wallpaper, the web server of the Studio app. The jobs run on the media task (low
// priority), never on LVGL's, so the UI stays fluid while files are read or decoded.
#define MEDIA_MAX_FILES 32
#define MEDIA_NAME 48
typedef enum { MEDIA_NONE, MEDIA_LIST, MEDIA_PREVIEW, MEDIA_SET_WALLPAPER, MEDIA_DELETE } media_job_t;
typedef struct {
    bool sd_ok;                               // the card is mounted
    uint8_t job;                              // media_job_t running (MEDIA_NONE: idle)
    uint32_t seq;                             // bumped on every change, for the UI
    uint8_t n_files;
    char files[MEDIA_MAX_FILES][MEDIA_NAME];  // JPEG files in /sdcard/upload, sorted
    char wallpaper[MEDIA_NAME];               // in use ("" = the built-in one)
    char preview_name[MEDIA_NAME];
    bool preview_ok;                          // g_media_preview holds preview_name
    char msg[64];                             // result of the last job ("" = none)
    uint32_t uploads;                         // files received by the web server since boot
    char last_upload[MEDIA_NAME];
    bool studio_on_card;                      // /sdcard/www/index.html(.gz) exists
} media_state_t;
extern media_state_t g_media;                 // under pet_lock()
extern uint16_t *g_media_preview;             // 410x502 RGB565 (PSRAM), valid while preview_ok
bool media_request(media_job_t job, const char *name);   // false while another job runs
#define FACE_W 410
#define FACE_H 502
bool face_decode_jpeg(const uint8_t *data, size_t len, uint16_t *out);   // FACE_W x FACE_H, centred crop, veil; any task
void face_set_wallpaper(uint16_t *px);        // LVGL lock held: px (PSRAM, FACE_W x FACE_H) becomes the wallpaper
bool media_wallpaper_load(uint8_t **jpeg, size_t *len);   // boot: the wallpaper from the microSD (heap_caps_free it); false = plain dark
int64_t watch_time_local(void);    // the clock (watch_rtc keeps local time: time())
lv_obj_t *face_build(void);        // LVGL lock held
void face_refresh(void);
void shell_show_face(void);        // the home screen

// pet_ui_sync.c (fork): the Meteo app (manual sync, Wi-Fi, CAP)
void sync_app_open(void);
void sync_app_close(void);
bool sync_app_back(void);
void sync_app_boot(void);
void sync_app_type(const char *text);   // tools/uisim: types into the open text field and confirms

// pet_ui_studio.c (fork): the Studio app (web server for Paty's Image-o-Matic)
void studio_app_open(void);
void studio_app_close(void);
bool studio_app_busy(void);   // serving: keep the screen on

// pet_ui_lang.c (fork): the language picker (from the Apps screen)
void lang_app_open(void);
const char *lang_dir(void);            // the card's lang folder (mounts the card), NULL without a card
void lang_select(const char *code);    // saves the choice ("" = source texts) and restarts the watch

// pet_ui_gallery.c (fork): the Galleria app (pick the wallpaper, delete uploads)
void gallery_app_open(void);
void gallery_app_close(void);
bool gallery_app_back(void);
void face_icon_rgb565(int scale, uint16_t bg565, uint16_t *out);   // the app icon (sun and cloud)

// pet_ui_timer.c (fork): Pomodoro and quick timers
void timer_app_open(void);
void timer_app_close(void);
bool timer_app_back(void);
void timer_app_boot(void);
bool timer_app_poll(void);       // true once when a countdown has just ended (starts ringing)
bool timer_app_active(void);
bool timer_app_ringing(void);
uint32_t timer_app_left_ms(void);   // while running, else 0
void timer_app_label(char *b, size_t n);
