// ESP32Watch Pet: board init, tasks and power. Game rules live in pet_core, drawing in
// pet_render, screens in pet_ui.c, radio in pet_radio.c, saves in pet_store.c and sound in
// pet_audio.c.
//
// Tasks (docs/PET_TECH.md, section 6):
//   ui_task     step + render + LVGL swap while the screen is on
//   radio_task  one passive scan per notification (radio on only during the scan)
//   system_task buttons, inactivity, scan schedule, saves, screen off (watch_power_screen_off)
#include "pet_app.h"

#include <string.h>
#include <time.h>

#include "bsp/esp-bsp.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "lvgl.h"
#include "nvs.h"
#include "pet_priv.h"
#include "pet_log.h"
#include "pet_radio.h"
#include "pet_store.h"
#include "pet_media.h"
#include "pet_weather.h"
#include "watch_battery.h"
#include "watch_buttons.h"
#include "watch_display.h"
#include "watch_launcher.h"
#include "watch_nvs.h"
#include "watch_power.h"
#include "watch_rtc.h"

#define LAUNCHER_NS "launcher" // read only: brightness and screen timeout set there
#define LOOP_MS 20
#define PWR_POLL_MS 50 // PWR comes over I2C: poll it, do not read it every loop
#define UI_MS 40
#define BATT_ON_S 30
#define BATT_OFF_S 120
#define SAVE_MIN_S 30
#define SAVE_BEAT_S 600
#define SCAN_RETRY_S 120
#define MAX_APS 40
#define SCAN_POLL_MS 5000
#define RTC_SANE_S 1704067200LL // 2024-01-01: an RTC below this has not been set

static const char *TAG = "pet_app";

pet_state_t g_pet;
volatile int g_batt_pct = -1;
volatile bool g_usb;
volatile bool g_batt_charging;
static volatile int s_batt_mv;

static SemaphoreHandle_t s_mu;
static SemaphoreHandle_t s_save_mu; // system_task and radio_task may both save
static TaskHandle_t s_radio;
static int s_timeout_s = 30;
static volatile bool s_screen_on = true;
static volatile bool s_scanning;
static volatile bool s_dirty;
static volatile bool s_force_save;
static int64_t s_last_save_s;
static int64_t s_retry_s;
static int64_t s_last_batt_s;

void pet_lock(void) { xSemaphoreTake(s_mu, portMAX_DELAY); }
void pet_unlock(void) { xSemaphoreGive(s_mu); }
// Game clock: the RTC, or in test mode a clock that runs s_speed times faster from the
// moment the speed was set, plus any jumps, filtered by pet_clock() (fork): it never goes
// back, and while the RTC is unset or behind the game it runs on the monotonic timer without
// replaying time (a reboot from test speed waits until real time catches up).
// The RTC is read as UTC; pet_set_utc_offset() gives the local hour. While the firmware keeps
// local time in the RTC without TZ (upstream), the offset is 0 and nothing changes.
static int s_speed = 1;
static int64_t s_speed_rtc, s_speed_game, s_skip;
static portMUX_TYPE s_clock_mux = portMUX_INITIALIZER_UNLOCKED;
static pet_clock_t s_clock;
static int64_t s_clock_floor; // g_pet.last_s when the session started (0: new game)
static volatile bool s_rtc_lost;
static int64_t rtc_now(void) { return (int64_t)time(NULL); }
int64_t pet_now_s(void)
{
    const int64_t rtc = rtc_now();
    const int64_t wall = (s_speed > 1 ? s_speed_game + (rtc - s_speed_rtc) * s_speed : rtc) + s_skip;
    const bool ok = !s_rtc_lost && rtc >= RTC_SANE_S;
    const uint32_t mono = pet_mono_ms();
    portENTER_CRITICAL(&s_clock_mux);
    const int64_t t = pet_clock(&s_clock, s_clock_floor ? s_clock_floor : wall, wall, ok, mono);
    portEXIT_CRITICAL(&s_clock_mux);
    return t;
}

// Seconds east of UTC for the current TZ (0 when TZ is not set). newlib has no tm_gmtoff.
static int32_t utc_offset_s(int64_t utc)
{
    const time_t t = (time_t)utc;
    struct tm lt, gt;
    localtime_r(&t, &lt);
    gmtime_r(&t, &gt);
    int days = lt.tm_yday - gt.tm_yday;
    if (lt.tm_year != gt.tm_year) {
        days = lt.tm_year > gt.tm_year ? 1 : -1;
    }
    return (int32_t)(days * 86400 + (lt.tm_hour - gt.tm_hour) * 3600 + (lt.tm_min - gt.tm_min) * 60);
}
int pet_time_speed(void) { return s_speed; }
void pet_set_time_speed(int mul)
{
    const int64_t game = pet_now_s() - s_skip;
    s_speed_rtc = rtc_now();
    s_speed_game = game;
    s_speed = mul < 1 ? 1 : mul;
}
void pet_skip_time(int64_t secs) { s_skip += secs; }
bool pet_in_launcher(void) { return watch_launcher_is_available(); }
uint32_t pet_mono_ms(void) { return (uint32_t)(esp_timer_get_time() / 1000); }
void pet_mark_dirty(void) { s_dirty = true; }
void pet_save_soon(void) { s_force_save = true; }

// Fork: watch face. The RTC and time() hold local time (watch_rtc.h, no TZ set).
int64_t watch_time_local(void) { return (int64_t)time(NULL); }

void pet_clock_set_local(int64_t local_s)
{
    const int64_t diff = local_s - rtc_now();
    if (!s_rtc_lost && diff > -2 && diff < 2) {
        return;
    }
    const time_t t = (time_t)local_s;
    struct tm tm;
    gmtime_r(&t, &tm);   // local seconds, no TZ: broken down as they are
    if (watch_rtc_set_datetime(&tm) != ESP_OK) {
        ESP_LOGW(TAG, "clock sync: RTC write failed");
        return;
    }
    ESP_LOGI(TAG, "clock sync: %04d-%02d-%02d %02d:%02d:%02d (%+lld s)", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday,
             tm.tm_hour, tm.tm_min, tm.tm_sec, (long long)diff);
    s_rtc_lost = false;   // pet_clock() now applies any absence it held back
}

// ---------- game setup and saves ----------

static void new_game(void)
{
    uint8_t key[PET_KEY_LEN];
    esp_fill_random(key, sizeof(key));
    // Without the RF subsystem the hardware RNG is weak: mix in the MAC and the boot timer.
    uint8_t mac[6];
    esp_efuse_mac_get_default(mac);
    uint64_t t = (uint64_t)esp_timer_get_time();
    for (size_t i = 0; i < sizeof(key); i++) {
        key[i] ^= mac[i % 6] ^ (uint8_t)(t >> (8 * (i % 8)));
    }
    pet_init(&g_pet, key, pet_now_s());
}

void pet_reset_game(void)
{
    pet_lock();
    new_game();
    pet_unlock();
    s_force_save = true;
}

static void save_now(void)
{
    static pet_state_t snap; // keep the 1.2 KB copy off the stack
    xSemaphoreTake(s_save_mu, portMAX_DELAY);
    pet_lock();
    snap = g_pet;
    pet_unlock();
    if (pet_store_save(&snap) == ESP_OK) {
        ESP_LOGI(TAG, "saved");
        s_dirty = false;
        s_last_save_s = rtc_now();
    }
    xSemaphoreGive(s_save_mu);
}

// Event-driven saves at most every SAVE_MIN_S, plus a heartbeat every SAVE_BEAT_S.
static void maybe_save(void)
{
    const int64_t now = rtc_now();   // real time: test speed must not multiply NVS writes
    const int64_t since = now - s_last_save_s;
    if (s_force_save || (s_dirty && since >= SAVE_MIN_S) || since >= SAVE_BEAT_S || since < 0) {
        s_force_save = false;
        save_now();
    }
}

// ---------- battery and scan schedule ----------

static void read_battery(int64_t now)
{
    s_last_batt_s = now;
    watch_battery_t b;
    if (watch_battery_read(&b) == ESP_OK) {
        g_batt_pct = b.present ? b.percent : -1;
        g_usb = b.usb;
        g_batt_charging = b.present && b.state == WATCH_BATTERY_CHARGING;
        s_batt_mv = b.millivolts;
    }
}

// One diary line per wall-clock hour (the first one right after boot, flagged), from the
// system task whether the screen is on or off.
static void telemetry_tick(void)
{
    static int64_t last_hour = -1;
    const int64_t now = rtc_now();
    if (now / 3600 == last_hour) {
        return;
    }
    const bool first = last_hour < 0;
    last_hour = now / 3600;
    read_battery(now);
    pet_lock();
    const uint32_t scans = g_pet.total_scans;
    pet_set_utc_offset(&g_pet, utc_offset_s(now));
    pet_unlock();
    pet_log_add(now, s_batt_mv, g_batt_pct,
                (uint8_t)((g_usb ? PET_LOG_USB : 0) | (s_screen_on ? PET_LOG_SCREEN_ON : 0) | (first ? PET_LOG_BOOT : 0)),
                scans);
}

// Fork (decision of 2026-12-05): the pet's background Wi-Fi scans are off, so the radio is used
// only by the Meteo app. No new signals: no signal coins, treats or accessories (PET_DESIGN.md,
// "Senales"). Set to 1 to bring them back (passive scans with the screen off, as upstream).
#define PET_WIFI_SCANS 0

static bool scan_due(void)
{
    if (!PET_WIFI_SCANS) {
        return false;
    }
    static int64_t last_real;
    const int64_t now = pet_now_s();
    // In test mode the game clock races ahead: keep at least a real minute between scans.
    if (s_speed > 1 && rtc_now() - last_real < 60) {
        return false;
    }
    pet_lock();
    int64_t next = g_pet.stage == PET_EGG ? PET_NEVER : pet_next_scan_s(&g_pet, now, g_usb, g_batt_pct);
    pet_unlock();
    if (next == PET_NEVER || now < next || now < s_retry_s) {
        return false;
    }
    last_real = rtc_now();
    return true;
}

// Claims the radio for one scan; false when one is already running or queued.
static bool claim_scan(void) { return !__atomic_exchange_n(&s_scanning, true, __ATOMIC_ACQ_REL); }

static void request_scan(void)
{
    if (claim_scan()) {
        ESP_LOGI(TAG, "scan requested (screen %s)", s_screen_on ? "on" : "off");
        xTaskNotifyGive(s_radio);
    }
}

void pet_radio_kick(void)
{
    if (s_radio) {
        xTaskNotifyGive(s_radio);
    }
}

static void radio_task(void *arg)
{
    static pet_ap_t aps[MAX_APS];
    for (;;) {
        // Woken by request_scan(). With the screen off on USB, watch_power_screen_off() never
        // calls stay_awake() (the chip does not sleep), so this task also checks the schedule
        // itself; on battery the check happens in stay_awake() because ticks stop in sleep.
        const bool notified = ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(SCAN_POLL_MS)) != 0;
        // Fork: a job of the Meteo app (manual sync, network list) goes first. It holds
        // s_scanning like a scan, so stay_awake() keeps the chip up until it is done.
        if (net_pending()) {
            const bool scan_asked = !claim_scan();   // request_scan() claimed it: scan afterwards
            net_run();
            if (!scan_asked) {
                s_scanning = false;
                continue;
            }
        } else if (!notified) {
            if (s_screen_on || !scan_due() || !claim_scan()) {
                continue;
            }
            ESP_LOGI(TAG, "scan requested (screen off, radio task)");
        } else if (!s_scanning) {
            continue;   // a kick for a job that already ran
        }
        const int n = pet_radio_scan(aps, MAX_APS);
        if (n < 0) {
            s_retry_s = pet_now_s() + SCAN_RETRY_S;
        } else {
            pet_lock();
            const int added = pet_ingest_scan(&g_pet, aps, (size_t)n, pet_now_s());
            const uint32_t scans = g_pet.total_scans;
            pet_unlock();
            ESP_LOGI(TAG, "scan #%u: %d networks, %d new signals", (unsigned)scans, n, added);
            s_dirty = true;
            if (!s_screen_on) {
                save_now(); // nobody is looking: persist before the chip sleeps again
            }
        }
        memset(aps, 0, sizeof(aps));
        s_scanning = false;
    }
}

// Called by watch_power_screen_off() on the system task about every 50 ms while it returns
// true and on each ~200 ms light-sleep wake after that. It starts due scans and saves the
// result, and keeps the chip awake until both are done.
static bool stay_awake(void)
{
    if (s_scanning || net_pending()) {
        return true;
    }
    const int64_t now = rtc_now();
    if (now - s_last_batt_s >= BATT_OFF_S) {
        read_battery(now);
    }
    telemetry_tick();
    if (scan_due()) {
        request_scan();
        return true;
    }
    if (s_force_save) {
        maybe_save();
    }
    return false;
}

// ---------- system task ----------

static void load_settings(int *brightness)
{
    nvs_handle_t h;
    uint8_t u8;
    uint16_t u16;
    if (nvs_open(LAUNCHER_NS, NVS_READONLY, &h) != ESP_OK) {
        return;
    }
    if (nvs_get_u8(h, "bright", &u8) == ESP_OK && u8 >= 10 && u8 <= 100) {
        *brightness = u8;
    }
    if (nvs_get_u16(h, "timeout", &u16) == ESP_OK && u16 >= 5 && u16 <= 600) {
        s_timeout_s = u16;
    }
    nvs_close(h);
}

#ifdef CONFIG_LV_USE_PERF_MONITOR
// Fork, diagnostic build only (CONFIG_LV_USE_PERF_MONITOR): counts the touch reads LVGL makes,
// how many saw a finger, and the longest gap between two reads while pressed. With the
// interrupt-driven touch (esp_lvgl_port event mode) a long gap means a jerky drag.
static lv_indev_read_cb_t s_touch_read;
static void touch_read_diag(lv_indev_t *indev, lv_indev_data_t *data)
{
    static uint32_t reads, pressed, max_gap, last_pressed_ms, t0;
    s_touch_read(indev, data);
    const uint32_t now = pet_mono_ms();
    reads++;
    if (data->state == LV_INDEV_STATE_PRESSED) {
        if (pressed && now - last_pressed_ms > max_gap) {
            max_gap = now - last_pressed_ms;
        }
        pressed++;
        last_pressed_ms = now;
    } else {
        last_pressed_ms = 0;
        if (pressed) {
            ESP_LOGI(TAG, "touch: %u reads (%u pressed) over %u ms, max gap while pressed %u ms", (unsigned)reads,
                     (unsigned)pressed, (unsigned)(now - t0), (unsigned)max_gap);
        }
        reads = pressed = max_gap = 0;
        t0 = now;
    }
}
static void touch_diag_install(void)
{
    lv_indev_t *in = lv_indev_get_next(NULL);
    if (in && lv_indev_get_type(in) == LV_INDEV_TYPE_POINTER) {
        s_touch_read = lv_indev_get_read_cb(in);
        lv_indev_set_read_cb(in, touch_read_diag);
        ESP_LOGW(TAG, "DIAGNOSTIC BUILD: LVGL performance and touch logs on");
    }
}
#endif

#ifdef CONFIG_LV_USE_PERF_MONITOR
// Diagnostic build only: at boot, goes through every screen by itself and marks each step in
// the log ("TOUR: ..."), so the LVGL sysmon lines (frame and render times) can be read per
// screen without touching the watch. The Labirinto needs the IMU and a game: not in the tour.
static void tour_step(const char *what, void (*fn)(int), int arg, int ms)
{
    ESP_LOGW(TAG, "TOUR: %s", what);
    if (bsp_display_lock(1000)) {
        lv_display_trigger_activity(NULL);
        fn(arg);
        bsp_display_unlock();
    }
    vTaskDelay(pdMS_TO_TICKS(ms));
}
static void t_apps(int a) { (void)a; shell_show_apps(); }
static void t_face(int a) { (void)a; shell_show_face(); }
static void t_open(int a) { shell_open(a); }
static void t_back(int a) { (void)a; shell_back(); }
static void tour_task(void *arg)
{
    (void)arg;
    vTaskDelay(pdMS_TO_TICKS(3000));
    for (int round = 0; round < 2; round++) {
        tour_step("face idle", t_face, 0, 2000);
        tour_step("swipe to apps", t_apps, 0, 1500);
        tour_step("swipe to face", t_face, 0, 1500);
        tour_step("apps", t_apps, 0, 1000);
        tour_step("open tamagochi", t_open, 0, 4000);
        tour_step("back to apps", t_back, 0, 1000);
        tour_step("open timer", t_open, 2, 2000);
        tour_step("back to apps", t_back, 0, 1000);
        tour_step("open meteo", t_open, 3, 2000);
        tour_step("back to apps", t_back, 0, 1000);
    }
    tour_step("apps", t_apps, 0, 1000);
    tour_step("open galleria", t_open, 5, 4000);
    tour_step("back to apps", t_back, 0, 1000);
    tour_step("open studio (serving)", t_open, 4, 120000);
    tour_step("back to apps", t_back, 0, 3000);
    tour_step("face, end", t_face, 0, 1000);
    ESP_LOGW(TAG, "TOUR: done");
    vTaskDelete(NULL);
}
#endif

static void ui_task(void *arg)
{
    for (;;) {
        if (s_screen_on) {
            pet_ui_tick();
        }
        vTaskDelay(pdMS_TO_TICKS(UI_MS));
    }
}

// Buttons follow core docs/ARCHITECTURE.md "Convencion De Botones": BOOT is the primary
// action (opens the food menu, or "again" after a game), PWR goes back; at the root it returns to the launcher, or
// turns the screen off when standalone.
static void system_task(void *arg)
{
    watch_boot_debouncer_t boot;
    watch_boot_debouncer_init(&boot, 0, 0);
    int64_t last_pwr = 0;
    for (;;) {
        const int64_t now_us = esp_timer_get_time();
        const watch_boot_event_t ev = watch_boot_debouncer_poll(&boot);
        bool pwr = false;
        if (now_us - last_pwr >= PWR_POLL_MS * 1000) {
            last_pwr = now_us;
            watch_pwr_key_take_short_press(&pwr);
        }

        bool consumed = false;
        bool sleep = false;
        bsp_display_lock(0);
        if (ev.down || pwr) {
            lv_display_trigger_activity(NULL);
        }
        if (pwr) {
            consumed = shell_back();
        }
        if (ev.short_press) {
            shell_boot();
        }
        shell_poll();   // fork: a timer that ends opens the Timer app and rings
        if (shell_busy()) {
            lv_display_trigger_activity(NULL);   // maze game (tilt, no touch) or a ringing timer
        }
        sleep = (pwr && !consumed && !watch_launcher_is_available()) ||
                lv_display_get_inactive_time(NULL) > (uint32_t)s_timeout_s * 1000;
        bsp_display_unlock();

        if (pwr && !consumed && watch_launcher_is_available()) {
            s_force_save = true;
            maybe_save();
            watch_launcher_exit();
        }

        const int64_t now = rtc_now();
        if (now - s_last_batt_s >= BATT_ON_S) {
            read_battery(now);
        }
        telemetry_tick();
        // Fork: no scans while the screen is on. A scan keeps the radio busy for ~2 s and on
        // USB one was due every minute, which made the touch and the animations stutter. Due
        // scans now start as soon as the screen turns off (stay_awake() on battery,
        // radio_task on USB); the weather update stays on screen-on, at most every 30 min.
        maybe_save();

        if (sleep) {
            s_force_save = true;
            maybe_save();
            s_screen_on = false;
            pet_sound_off();
            ESP_LOGI(TAG, "screen off");
            // Must not hold the LVGL lock: watch_power stops LVGL and takes it itself.
            // fork: a running timer wakes the screen when it ends
            const watch_wake_t why = watch_power_screen_off(shell_sleep_timeout_ms(), stay_awake);
            ESP_LOGI(TAG, "Woke up by %s", why == WATCH_WAKE_BOOT ? "BOOT" : why == WATCH_WAKE_PWR ? "PWR" : "timeout");
            s_screen_on = true;
            read_battery(rtc_now());   // fork: the watch face shows the battery at once
            watch_boot_debouncer_init(&boot, 0, 0); // the waking press is not an action
            if (bsp_display_lock(1000)) {
                lv_display_trigger_activity(NULL);
                shell_poll();
                shell_wake();
                bsp_display_unlock();
            }
        }
        vTaskDelay(pdMS_TO_TICKS(LOOP_MS));
    }
}

esp_err_t pet_app_start(void)
{
    esp_err_t err = watch_nvs_init();
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "NVS unavailable: %s", esp_err_to_name(err));
    }
    int brightness = 80;
    load_settings(&brightness);

    // The IMU and speaker amp may still be on from another app (esp_restart() does not
    // reset them).
    watch_power_quiet_peripherals();

    s_mu = xSemaphoreCreateMutex();
    s_save_mu = xSemaphoreCreateMutex();
    if (s_mu == NULL || s_save_mu == NULL) {
        return ESP_ERR_NO_MEM;
    }
    if (watch_battery_init() != ESP_OK) {
        ESP_LOGW(TAG, "battery unavailable");
    }
    if ((err = watch_rtc_init(false)) != ESP_OK) {
        ESP_LOGW(TAG, "RTC unavailable: %s", esp_err_to_name(err));
    }

    // Game: load the save, or start with a new egg. A clock that lost its time re-anchors
    // the pet instead of simulating a bogus gap.
    // Fork: with an unset RTC pet_clock() resumes from the save and replays nothing; the
    // absence is applied once the RTC is right again (>= the game time).
    s_rtc_lost = watch_rtc_time_was_lost();
    if (s_rtc_lost) {
        ESP_LOGW(TAG, "RTC lost its time: no catch-up until it is set");
    }
    pet_log_load();
    weather_init();   // fork: last weather from NVS for the watch face
    media_init();     // fork: the wallpaper picked in Galleria (decoded by face_build)
    media_lang_boot(); // fork: UI language from the microSD (pet_i18n.h), before any screen
    if (!pet_store_load(&g_pet)) {
        new_game();
        s_force_save = true;
    } else {
        s_clock_floor = g_pet.last_s;
    }
    pet_set_utc_offset(&g_pet, utc_offset_s(rtc_now()));
    {
        const int64_t now = pet_now_s();
        pet_lock();
        pet_step(&g_pet, now);       // the absence, applied once
        pet_user_seen(&g_pet, now);  // turning the watch on is a return: grace if it is dying
        if (g_pet.events & (EVT_CRITICAL | EVT_GRACE | EVT_DIED | EVT_RECOVERED)) {   // the UI shows them
            s_force_save = true;
        }
        pet_unlock();
    }
    read_battery(rtc_now());
    s_last_save_s = rtc_now();
    pet_audio_init();
    pet_sound_volume(g_pet.volume); // the save just loaded (or forced for a new game) is the last one
    ESP_LOGI(TAG, "sound volume %u of %d", (unsigned)g_pet.volume, PET_VOL_MAX);

    watch_display_config_t display = WATCH_DISPLAY_CONFIG_DEFAULT();
    display.brightness = brightness;
    display.buffer_lines = 20; // leaves RAM for WiFi (PET_TECH section 5)
    if (watch_display_start(&display) == NULL) {
        return ESP_FAIL;
    }
    if ((err = watch_boot_button_init()) != ESP_OK) {
        ESP_LOGW(TAG, "BOOT button unavailable: %s", esp_err_to_name(err));
    }
    if ((err = watch_pwr_key_init()) != ESP_OK) {
        ESP_LOGW(TAG, "PWR key unavailable: %s", esp_err_to_name(err));
    }

    if (!bsp_display_lock(0)) {
        return ESP_ERR_TIMEOUT;
    }
    shell_init();   // fork: Apps menu, Tamagochi, Labirinto, Timer
#ifdef CONFIG_LV_USE_PERF_MONITOR
    touch_diag_install();
    xTaskCreate(tour_task, "tour", 4096, NULL, 2, NULL);
#endif
    bsp_display_unlock();

    if (xTaskCreate(radio_task, "radio", 8192, NULL, 3, &s_radio) != pdPASS ||
        xTaskCreate(ui_task, "ui", 9216, NULL, 4, NULL) != pdPASS ||
        xTaskCreate(system_task, "system", 6144, NULL, 5, NULL) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    ESP_LOGI(TAG, "Ready (%s, screen timeout %d s)", watch_launcher_is_available() ? "launcher app" : "standalone",
             s_timeout_s);
    return ESP_OK;
}
