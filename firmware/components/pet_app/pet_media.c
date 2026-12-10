// microSD media for the Studio and Galleria apps (fork esp32-watch, Project.md).
//   card      mounted on first use (Galleria, Studio, a wallpaper from the card at boot), never
//             formatted (CONFIG_BSP_SD_FORMAT_ON_MOUNT_FAIL off): a card that does not mount
//             is left as it is
//   uploads   JPEG files in /sdcard/upload, written by the web server, listed by Galleria
//   wallpaper the file picked in Galleria (NVS "watch"/"wall"), decoded at boot; a missing or
//             broken file falls back to the default one, /sdcard/sfondo.jpg (not in the
//             firmware since 2026-12-05: 31 KB of flash), and without that to plain dark
//   server    while the Studio app is open (NET_SERVE in pet_weather.c): Paty's Image-o-Matic
//             from /sdcard/www (pack-sd.mjs, .gz files), GET /api/state ({"still": true}: the
//             Studio sends one JPEG), POST /api/upload (multipart, field "file"). Without
//             /sdcard/www a small built-in page uploads a photo resized in the browser.
// UX first: file reading and JPEG decoding run on the media task, the server on its own task,
// both below the UI tasks (LVGL 4, ui 4, radio 3); the LVGL lock is only taken to swap a
// finished wallpaper in.
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "bsp/esp32_s3_touch_amoled_2_06.h"
#include "esp_heap_caps.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "nvs.h"
#include "pet_gfx.h"
#include "pet_media.h"
#include "pet_priv.h"

#define ROOT "/sdcard"
#define UPLOAD_DIR ROOT "/upload"
#define WWW_DIR ROOT "/www"
#define DEFAULT_WALL ROOT "/sfondo.jpg"   // "Sfondo predefinito" (components/pet_app/wallpapers/sfondo.jpg)
#define NVS_NS "watch"
#define NVS_WALL "wall"
#define NVS_LANG "lang"
#define LANG_DIR ROOT "/lang"
#define FILE_MAX (3 * 1024 * 1024)    // a JPEG larger than this is refused (Studio sends ~60 KB)
#define UPLOAD_MAX (FILE_MAX + 4096)  // with the multipart headers
#define IO_BUF 4096
#define MEDIA_STACK 5120
#define MEDIA_PRIO 2
#define HTTPD_PRIO 2
#define PX_BYTES ((size_t)FACE_W * FACE_H * 2)

static const char *TAG = "media";

media_state_t g_media;
uint16_t *g_media_preview;

static SemaphoreHandle_t s_sd_mu;
static bool s_mounted;
static TaskHandle_t s_task;
static volatile uint8_t s_job;
static char s_job_name[MEDIA_NAME];
static httpd_handle_t s_httpd;
static volatile int64_t s_last_req_us;

// ---------- helpers ----------

static void set_msg(const char *msg)
{
    pet_lock();
    snprintf(g_media.msg, sizeof(g_media.msg), "%s", msg);
    g_media.seq++;
    pet_unlock();
}

static bool ends_with(const char *s, const char *suffix)
{
    const size_t n = strlen(s), m = strlen(suffix);
    return n >= m && !strcasecmp(s + n - m, suffix);
}

static bool is_jpeg_name(const char *n) { return n[0] != '.' && (ends_with(n, ".jpg") || ends_with(n, ".jpeg")); }

// A file name in /sdcard/upload, never a path.
static bool valid_name(const char *n)
{
    const size_t len = strnlen(n, MEDIA_NAME);
    return len > 0 && len < MEDIA_NAME && !strchr(n, '/') && !strchr(n, '\\') && is_jpeg_name(n);
}

static bool sd_mount(void)
{
    xSemaphoreTake(s_sd_mu, portMAX_DELAY);
    if (!s_mounted) {
        const int64_t t0 = esp_timer_get_time();
        const esp_err_t e = bsp_sdcard_mount();
        s_mounted = e == ESP_OK;
        if (s_mounted) {
            mkdir(UPLOAD_DIR, 0775);   // EEXIST is fine
            ESP_LOGI(TAG, "card mounted in %d ms", (int)((esp_timer_get_time() - t0) / 1000));
        } else {
            ESP_LOGW(TAG, "card not mounted: %s", esp_err_to_name(e));
        }
        pet_lock();
        g_media.sd_ok = s_mounted;
        pet_unlock();
    }
    xSemaphoreGive(s_sd_mu);
    return s_mounted;
}

// The whole file in PSRAM; heap_caps_free() it.
static uint8_t *read_file(const char *path, size_t *len)
{
    struct stat st;
    if (stat(path, &st) != 0 || st.st_size <= 0 || st.st_size > FILE_MAX) {
        return NULL;
    }
    uint8_t *buf = heap_caps_malloc((size_t)st.st_size, MALLOC_CAP_SPIRAM);
    FILE *f = buf ? fopen(path, "rb") : NULL;
    if (!f) {
        heap_caps_free(buf);
        return NULL;
    }
    const size_t n = fread(buf, 1, (size_t)st.st_size, f);
    fclose(f);
    if (n != (size_t)st.st_size) {
        heap_caps_free(buf);
        return NULL;
    }
    *len = n;
    return buf;
}

// name "" = the default wallpaper (DEFAULT_WALL); without that file, plain dark.
static bool decode_named(const char *name, uint16_t *out)
{
    char path[sizeof(UPLOAD_DIR) + MEDIA_NAME + 1];
    if (name[0]) {
        snprintf(path, sizeof(path), UPLOAD_DIR "/%s", name);
    } else {
        snprintf(path, sizeof(path), DEFAULT_WALL);
    }
    size_t len = 0;
    uint8_t *data = read_file(path, &len);
    if (!data) {
        if (name[0]) {
            return false;
        }
        const uint16_t dark = pet_rgb565(0x1a1c2c);   // DARK, as the face without a wallpaper
        for (size_t i = 0; i < (size_t)FACE_W * FACE_H; i++) {
            out[i] = dark;
        }
        return true;
    }
    const int64_t t0 = esp_timer_get_time();
    const bool ok = face_decode_jpeg(data, len, out);
    ESP_LOGI(TAG, "decoded %u B in %d ms", (unsigned)len, (int)((esp_timer_get_time() - t0) / 1000));
    heap_caps_free(data);
    return ok;
}

static void save_wallpaper_name(const char *name)
{
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) != ESP_OK) {
        return;
    }
    if (name[0]) {
        nvs_set_str(h, NVS_WALL, name);
    } else {
        nvs_erase_key(h, NVS_WALL);
    }
    nvs_commit(h);
    nvs_close(h);
}

// ---------- jobs (media task) ----------

typedef struct {
    char name[MEDIA_NAME];
    time_t mtime;
} entry_t;

static int entry_cmp(const void *a, const void *b)
{
    const entry_t *x = a, *y = b;
    if (x->mtime != y->mtime) {
        return x->mtime > y->mtime ? -1 : 1;   // newest first
    }
    return strcmp(x->name, y->name);
}

// JPEG files in /sdcard/upload (all of them: `count` may exceed `max`).
static int scan_uploads(entry_t *out, int max)
{
    DIR *d = opendir(UPLOAD_DIR);
    if (!d) {
        return 0;
    }
    int n = 0;
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        if (e->d_type == DT_DIR || !valid_name(e->d_name)) {
            continue;
        }
        if (out && n < max) {
            const size_t len = strnlen(e->d_name, MEDIA_NAME - 1);   // valid_name(): shorter than MEDIA_NAME
            memcpy(out[n].name, e->d_name, len);
            out[n].name[len] = 0;
            char path[sizeof(UPLOAD_DIR) + MEDIA_NAME + 1];
            snprintf(path, sizeof(path), UPLOAD_DIR "/%s", out[n].name);
            struct stat st;
            out[n].mtime = stat(path, &st) == 0 ? st.st_mtime : 0;
        }
        n++;
    }
    closedir(d);
    return n;
}

static bool studio_on_card(void)
{
    struct stat st;
    return stat(WWW_DIR "/index.html.gz", &st) == 0 || stat(WWW_DIR "/index.html", &st) == 0;
}

static void job_list(void)
{
    static entry_t list[MEDIA_MAX_FILES];
    if (!sd_mount()) {
        set_msg(N_("Scheda microSD non trovata"));
        return;
    }
    const int total = scan_uploads(list, MEDIA_MAX_FILES);
    const int n = total < MEDIA_MAX_FILES ? total : MEDIA_MAX_FILES;
    qsort(list, (size_t)n, sizeof(list[0]), entry_cmp);
    const bool www = studio_on_card();
    pet_lock();
    g_media.n_files = (uint8_t)n;
    for (int i = 0; i < n; i++) {
        memcpy(g_media.files[i], list[i].name, MEDIA_NAME);
    }
    g_media.studio_on_card = www;
    g_media.msg[0] = 0;
    g_media.seq++;
    pet_unlock();
}

static void job_preview(const char *name)
{
    if (!g_media_preview) {
        g_media_preview = heap_caps_malloc(PX_BYTES, MALLOC_CAP_SPIRAM);
    }
    if (!g_media_preview || !sd_mount()) {
        set_msg(g_media_preview ? N_("Scheda microSD non trovata") : N_("Memoria piena"));
        return;
    }
    const bool ok = decode_named(name, g_media_preview);
    pet_lock();
    g_media.preview_ok = ok;
    snprintf(g_media.preview_name, sizeof(g_media.preview_name), "%s", name);
    snprintf(g_media.msg, sizeof(g_media.msg), "%s", ok ? "" : "Immagine non leggibile (serve un JPEG)");
    g_media.seq++;
    pet_unlock();
}

static bool apply_wallpaper(const char *name)
{
    uint16_t *px = heap_caps_malloc(PX_BYTES, MALLOC_CAP_SPIRAM);
    if (!px) {
        set_msg(N_("Memoria piena"));
        return false;
    }
    pet_lock();
    const bool same = g_media.preview_ok && !strcmp(g_media.preview_name, name);
    pet_unlock();
    bool ok;
    if (same) {   // already decoded for the preview: a copy is a few ms
        memcpy(px, g_media_preview, PX_BYTES);
        ok = true;
    } else {
        ok = sd_mount() && decode_named(name, px);
    }
    if (!ok) {
        heap_caps_free(px);
        set_msg(N_("Immagine non leggibile (serve un JPEG)"));
        return false;
    }
    bsp_display_lock(0);
    face_set_wallpaper(px);   // the face owns px now
    bsp_display_unlock();
    save_wallpaper_name(name);
    pet_lock();
    snprintf(g_media.wallpaper, sizeof(g_media.wallpaper), "%s", name);
    g_media.seq++;
    pet_unlock();
    return true;
}

static void job_set_wallpaper(const char *name)
{
    if (apply_wallpaper(name)) {
        set_msg(N_("Sfondo cambiato"));
    }
}

static void job_delete(const char *name)
{
    if (!name[0] || !sd_mount()) {
        return;
    }
    char path[sizeof(UPLOAD_DIR) + MEDIA_NAME + 1];
    snprintf(path, sizeof(path), UPLOAD_DIR "/%s", name);
    if (unlink(path) != 0) {
        ESP_LOGW(TAG, "delete failed: errno %d", errno);
        set_msg(N_("Non riesco a eliminarla"));
        return;
    }
    pet_lock();
    const bool was_wall = !strcmp(g_media.wallpaper, name);
    if (!strcmp(g_media.preview_name, name)) {
        g_media.preview_ok = false;
        g_media.preview_name[0] = 0;
    }
    pet_unlock();
    if (was_wall) {
        apply_wallpaper("");   // back to the built-in one
    }
    job_list();
    set_msg(was_wall ? N_("Eliminata: torna lo sfondo predefinito") : N_("Eliminata"));
}

static void media_task(void *arg)
{
    (void)arg;
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        const uint8_t job = s_job;
        char name[MEDIA_NAME];
        memcpy(name, s_job_name, sizeof(name));
        switch (job) {
        case MEDIA_LIST: job_list(); break;
        case MEDIA_PREVIEW: job_preview(name); break;
        case MEDIA_SET_WALLPAPER: job_set_wallpaper(name); break;
        case MEDIA_DELETE: job_delete(name); break;
        default: break;
        }
        pet_lock();
        g_media.job = MEDIA_NONE;
        g_media.seq++;
        pet_unlock();
        s_job = MEDIA_NONE;
    }
}

bool media_request(media_job_t job, const char *name)
{
    if (name && name[0] && !valid_name(name)) {
        return false;
    }
    if (!s_task && xTaskCreate(media_task, "media", MEDIA_STACK, NULL, MEDIA_PRIO, &s_task) != pdPASS) {
        s_task = NULL;
        return false;
    }
    pet_lock();
    const bool busy = g_media.job != MEDIA_NONE;
    if (!busy) {
        g_media.job = (uint8_t)job;
        g_media.msg[0] = 0;
        g_media.seq++;
    }
    pet_unlock();
    if (busy) {
        return false;
    }
    snprintf(s_job_name, sizeof(s_job_name), "%s", name ? name : "");
    s_job = (uint8_t)job;
    xTaskNotifyGive(s_task);
    return true;
}

// ---------- boot ----------

void media_init(void)
{
    s_sd_mu = xSemaphoreCreateMutex();
    nvs_handle_t h;
    char name[MEDIA_NAME] = "";
    if (nvs_open(NVS_NS, NVS_READONLY, &h) == ESP_OK) {
        size_t len = sizeof(name);
        if (nvs_get_str(h, NVS_WALL, name, &len) != ESP_OK || !valid_name(name)) {
            name[0] = 0;
        }
        nvs_close(h);
    }
    pet_lock();
    memcpy(g_media.wallpaper, name, sizeof(name));
    pet_unlock();
}

// ---------- language (pet_i18n.h) ----------

void media_lang_boot(void)
{
    if (!sd_mount()) {
        return;   // no card: the texts as written in the code
    }
    char code[16] = "";
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READONLY, &h) == ESP_OK) {
        size_t len = sizeof(code);
        if (nvs_get_str(h, NVS_LANG, code, &len) != ESP_OK) {
            code[0] = 0;
        }
        nvs_close(h);
    }
    if (!strcmp(code, "-")) {
        return;   // "Testo originale" picked on the watch
    }
    const int64_t t0 = esp_timer_get_time();
    const bool ok = i18n_load(LANG_DIR, code);   // "" = config.json's default
    ESP_LOGI(TAG, "language %s in %d ms", ok ? i18n_current() : "(none)", (int)((esp_timer_get_time() - t0) / 1000));
}

const char *lang_dir(void) { return sd_mount() ? LANG_DIR : NULL; }

void lang_select(const char *code)
{
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_str(h, NVS_LANG, code[0] ? code : "-");
        nvs_commit(h);
        nvs_close(h);
    }
    ESP_LOGI(TAG, "language %s: restart", code[0] ? code : "(source texts)");
    esp_restart();
}

bool media_wallpaper_load(uint8_t **jpeg, size_t *len)
{
    if (!sd_mount()) {
        return false;   // no card: plain dark
    }
    *jpeg = NULL;
    if (g_media.wallpaper[0]) {
        char path[sizeof(UPLOAD_DIR) + MEDIA_NAME + 1];
        snprintf(path, sizeof(path), UPLOAD_DIR "/%s", g_media.wallpaper);
        *jpeg = read_file(path, len);
        if (!*jpeg) {
            ESP_LOGW(TAG, "wallpaper file missing: default one");
        }
    }
    if (!*jpeg) {
        *jpeg = read_file(DEFAULT_WALL, len);
    }
    return *jpeg != NULL;
}

// ---------- web server ----------

static void touch_activity(void) { s_last_req_us = esp_timer_get_time(); }

uint32_t media_server_idle_s(void) { return (uint32_t)((esp_timer_get_time() - s_last_req_us) / 1000000); }

static esp_err_t send_json(httpd_req_t *req, const char *status, const char *json)
{
    httpd_resp_set_status(req, status);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_sendstr(req, json);
}

static esp_err_t on_state(httpd_req_t *req)
{
    touch_activity();
    char b[160];
    snprintf(b, sizeof(b),
             "{\"device\":\"esp32-watch\",\"still\":true,\"width\":%d,\"height\":%d,\"files\":%d,\"max_files\":%d}",
             FACE_W, FACE_H, scan_uploads(NULL, 0), MEDIA_MAX_FILES);
    return send_json(req, "200 OK", b);
}

// A safe, unused name in /sdcard/upload from the browser's file name.
static void upload_name(const char *given, char *out, size_t n)
{
    char base[32];
    size_t k = 0;
    for (const char *p = given; *p && *p != '.' && k < sizeof(base) - 1; p++) {
        const char c = *p;
        if (isalnum((unsigned char)c) || c == '-' || c == '_') {
            base[k++] = c;
        }
    }
    base[k] = 0;
    if (!k) {
        snprintf(base, sizeof(base), "foto");
    }
    struct stat st;
    for (int i = 1; i < 1000; i++) {
        if (i == 1) {
            snprintf(out, n, "%s.jpg", base);
        } else {
            snprintf(out, n, "%s-%d.jpg", base, i);
        }
        char path[sizeof(UPLOAD_DIR) + MEDIA_NAME + 1];
        snprintf(path, sizeof(path), UPLOAD_DIR "/%s", out);
        if (stat(path, &st) != 0) {
            return;
        }
    }
}

static int recv_some(httpd_req_t *req, char *buf, size_t n)
{
    for (int tries = 0; tries < 5; tries++) {
        const int r = httpd_req_recv(req, buf, n);
        if (r != HTTPD_SOCK_ERR_TIMEOUT) {
            return r;
        }
    }
    return -1;
}

static const char *memfind(const char *hay, size_t n, const char *needle, size_t m)
{
    if (m == 0 || n < m) {
        return NULL;
    }
    for (size_t i = 0; i + m <= n; i++) {
        if (hay[i] == needle[0] && !memcmp(hay + i, needle, m)) {
            return hay + i;
        }
    }
    return NULL;
}

// POST /api/upload: multipart/form-data, the first part is the file. Streamed to the card
// through a 4 KB buffer (the whole body never sits in RAM), then renamed into place.
static esp_err_t on_upload(httpd_req_t *req)
{
    touch_activity();
    char ctype[128];
    char delim[80] = "\r\n--";
    if (httpd_req_get_hdr_value_str(req, "Content-Type", ctype, sizeof(ctype)) != ESP_OK) {
        return send_json(req, "400 Bad Request", "{\"error\":\"Multipart upload expected.\"}");
    }
    const char *bd = strstr(ctype, "boundary=");
    if (!bd || strlen(bd + 9) > sizeof(delim) - 5) {
        return send_json(req, "400 Bad Request", "{\"error\":\"Multipart upload expected.\"}");
    }
    strncat(delim, bd + 9, sizeof(delim) - strlen(delim) - 1);
    char *semi = strchr(delim, ';');
    if (semi) {
        *semi = 0;
    }
    const size_t dlen = strlen(delim);
    if (req->content_len > UPLOAD_MAX) {
        return send_json(req, "413 Payload Too Large", "{\"error\":\"Image too large for the watch.\"}");
    }
    if (!sd_mount()) {
        return send_json(req, "503 Service Unavailable", "{\"error\":\"No microSD card in the watch.\"}");
    }
    if (scan_uploads(NULL, 0) >= MEDIA_MAX_FILES) {
        return send_json(req, "507 Insufficient Storage",
                         "{\"error\":\"Galleria is full: delete some images on the watch first.\"}");
    }

    char *buf = heap_caps_malloc(IO_BUF + 1, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA);
    if (!buf) {
        return send_json(req, "503 Service Unavailable", "{\"error\":\"Out of memory.\"}");
    }
    const char *err = NULL;
    size_t len = 0, left = req->content_len;
    // 1. the part headers: everything up to the first blank line
    const char *body = NULL;
    while (!body) {
        if (len == IO_BUF || !left) {
            err = "Bad multipart body.";
            break;
        }
        const int r = recv_some(req, buf + len, IO_BUF - len < left ? IO_BUF - len : left);
        if (r <= 0) {
            err = "Upload interrupted.";
            break;
        }
        len += (size_t)r;
        left -= (size_t)r;
        buf[len] = 0;
        const char *hdr_end = memfind(buf, len, "\r\n\r\n", 4);
        if (hdr_end) {
            body = hdr_end + 4;
        }
    }
    char final_name[MEDIA_NAME] = "";
    FILE *f = NULL;
    size_t written = 0;
    if (!err) {
        char given[64] = "";
        const char *fn = memfind(buf, (size_t)(body - buf), "filename=\"", 10);
        if (fn) {
            fn += 10;
            size_t k = 0;
            while (fn < body && *fn != '"' && k < sizeof(given) - 1) {
                given[k++] = *fn++;
            }
            given[k] = 0;
        }
        upload_name(given, final_name, sizeof(final_name));
        f = fopen(UPLOAD_DIR "/upload.tmp", "wb");
        if (!f) {
            err = "Cannot write on the microSD card.";
        }
        len -= (size_t)(body - buf);
        memmove(buf, body, len);
    }
    // 2. the file data, up to "\r\n--boundary"; the last dlen-1 bytes wait for the next read
    bool done = false;
    while (!err && !done) {
        const char *end = memfind(buf, len, delim, dlen);
        size_t out = end ? (size_t)(end - buf) : (len >= dlen ? len - (dlen - 1) : 0);
        if (written == 0 && out >= 2 && ((uint8_t)buf[0] != 0xFF || (uint8_t)buf[1] != 0xD8)) {
            err = "Only JPEG images can be saved on the watch.";
            break;
        }
        if (written + out > FILE_MAX) {
            err = "Image too large for the watch.";
            break;
        }
        if (out && fwrite(buf, 1, out, f) != out) {
            err = "The microSD card is full or not writable.";
            break;
        }
        written += out;
        if (end) {
            done = true;
            break;
        }
        len -= out;
        memmove(buf, buf + out, len);
        if (!left) {
            err = "Bad multipart body.";
            break;
        }
        const int r = recv_some(req, buf + len, IO_BUF - len < left ? IO_BUF - len : left);
        if (r <= 0) {
            err = "Upload interrupted.";
            break;
        }
        len += (size_t)r;
        left -= (size_t)r;
    }
    if (f && fclose(f) != 0 && !err) {
        err = "The microSD card is full or not writable.";
    }
    // drain what is left (closing boundary), so the browser reads the answer
    while (!err && left) {
        const int r = recv_some(req, buf, left < IO_BUF ? left : IO_BUF);
        if (r <= 0) {
            break;
        }
        left -= (size_t)r;
    }
    heap_caps_free(buf);
    if (!err && written < 4) {
        err = "Empty file.";
    }
    if (!err) {
        char path[sizeof(UPLOAD_DIR) + MEDIA_NAME + 1];
        snprintf(path, sizeof(path), UPLOAD_DIR "/%s", final_name);
        if (rename(UPLOAD_DIR "/upload.tmp", path) != 0) {
            err = "Cannot write on the microSD card.";
        }
    }
    if (err) {
        unlink(UPLOAD_DIR "/upload.tmp");
        ESP_LOGW(TAG, "upload refused: %s", err);
        char b[120];
        snprintf(b, sizeof(b), "{\"error\":\"%s\"}", err);
        return send_json(req, "400 Bad Request", b);
    }
    ESP_LOGI(TAG, "upload saved: %u B", (unsigned)written);
    pet_lock();
    g_media.uploads++;
    memcpy(g_media.last_upload, final_name, sizeof(final_name));
    g_media.seq++;
    pet_unlock();
    touch_activity();
    char b[160];
    snprintf(b, sizeof(b), "{\"ok\":true,\"message\":\"%s\"}", final_name);
    return send_json(req, "200 OK", b);
}

// Built-in page when the Studio is not on the card: pick a photo, the browser crops it to
// the watch (410x502) and sends a JPEG.
static const char FALLBACK_HTML[] =
    "<!doctype html><html lang=it><meta charset=utf-8><meta name=viewport content='width=device-width'>"
    "<title>esp32-watch</title><style>body{font:16px sans-serif;background:#1a1c2c;color:#f4f4f4;"
    "max-width:30em;margin:2em auto;padding:0 1em}canvas{width:205px;border-radius:24px;display:block;"
    "margin:1em 0}button{font-size:1em;padding:.6em 1.2em}</style><h1>Foto per l'orologio</h1>"
    "<p>Paty's Image-o-Matic non e' sulla microSD (cartella www): qui puoi caricare una foto, ritagliata "
    "a 410x502.</p><input type=file id=f accept=image/*><canvas id=c width=410 height=502></canvas>"
    "<button id=b disabled>Carica sull'orologio</button><p id=m></p><script>"
    "const c=document.getElementById('c'),x=c.getContext('2d'),b=document.getElementById('b'),"
    "m=document.getElementById('m');let n='foto';"
    "document.getElementById('f').onchange=async e=>{const f=e.target.files[0];if(!f)return;"
    "n=f.name.replace(/\\.[^.]*$/,'');const i=await createImageBitmap(f),s=Math.max(410/i.width,502/i.height);"
    "x.fillStyle='#1a1c2c';x.fillRect(0,0,410,502);x.drawImage(i,(410-i.width*s)/2,(502-i.height*s)/2,"
    "i.width*s,i.height*s);b.disabled=false};"
    "b.onclick=()=>c.toBlob(async j=>{b.disabled=true;m.textContent='Invio...';const d=new FormData();"
    "d.append('file',j,n+'.jpg');try{const r=await fetch('/api/upload',{method:'POST',body:d}),"
    "o=await r.json();m.textContent=r.ok?'Salvata: '+o.message+'. Sceglila in Galleria.':o.error}"
    "catch(e){m.textContent='Errore: '+e}b.disabled=false},'image/jpeg',0.88)</script></html>";

static const char *mime(const char *path)
{
    static const struct {
        const char *ext, *type;
    } T[] = {{".html", "text/html; charset=utf-8"}, {".js", "text/javascript"}, {".css", "text/css"},
             {".woff2", "font/woff2"}, {".svg", "image/svg+xml"}, {".png", "image/png"}, {".jpg", "image/jpeg"},
             {".gif", "image/gif"}, {".json", "application/json"}, {".txt", "text/plain; charset=utf-8"},
             {".ico", "image/x-icon"}, {".webmanifest", "application/manifest+json"}};
    for (size_t i = 0; i < sizeof(T) / sizeof(T[0]); i++) {
        if (ends_with(path, T[i].ext)) {
            return T[i].type;
        }
    }
    return "application/octet-stream";
}

// GET /*: files of the Studio from /sdcard/www, the .gz copy when there is one.
static esp_err_t on_file(httpd_req_t *req)
{
    touch_activity();
    char uri[128];
    size_t k = 0;
    for (const char *p = req->uri; *p && *p != '?' && *p != '#' && k < sizeof(uri) - 1; p++) {
        uri[k++] = *p;
    }
    uri[k] = 0;
    if (strstr(uri, "..") || uri[0] != '/') {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, NULL);
        return ESP_FAIL;
    }
    if (!strcmp(uri, "/")) {
        snprintf(uri, sizeof(uri), "/index.html");
    }
    const bool index = !strcmp(uri, "/index.html");
    char path[sizeof(WWW_DIR) + sizeof(uri) + 4];
    char accept[64] = "";
    httpd_req_get_hdr_value_str(req, "Accept-Encoding", accept, sizeof(accept));
    bool gz = false;
    FILE *f = NULL;
    if (sd_mount()) {
        if (strstr(accept, "gzip")) {
            snprintf(path, sizeof(path), WWW_DIR "%s.gz", uri);
            f = fopen(path, "rb");
            gz = f != NULL;
        }
        if (!f) {
            snprintf(path, sizeof(path), WWW_DIR "%s", uri);
            f = fopen(path, "rb");
        }
    }
    if (!f) {
        if (index) {
            httpd_resp_set_type(req, "text/html; charset=utf-8");
            httpd_resp_set_hdr(req, "Cache-Control", "no-cache");
            return httpd_resp_send(req, FALLBACK_HTML, sizeof(FALLBACK_HTML) - 1);
        }
        httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, NULL);
        return ESP_FAIL;
    }
    httpd_resp_set_type(req, mime(uri));
    if (gz) {
        httpd_resp_set_hdr(req, "Content-Encoding", "gzip");
    }
    httpd_resp_set_hdr(req, "Cache-Control",
                       !strncmp(uri, "/assets/", 8) ? "public, max-age=31536000, immutable" : "no-cache");
    char *buf = heap_caps_malloc(IO_BUF, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA);
    esp_err_t rc = buf ? ESP_OK : ESP_ERR_NO_MEM;
    size_t n;
    while (rc == ESP_OK && (n = fread(buf, 1, IO_BUF, f)) > 0) {
        rc = httpd_resp_send_chunk(req, buf, (ssize_t)n);
        touch_activity();   // a large file counts as activity
    }
    fclose(f);
    heap_caps_free(buf);
    if (rc != ESP_OK) {
        httpd_resp_sendstr_chunk(req, NULL);
        return ESP_FAIL;
    }
    return httpd_resp_send_chunk(req, NULL, 0);
}

bool media_server_start(void)
{
    if (s_httpd) {
        return true;
    }
    if (!s_sd_mu) {
        return false;
    }
    const bool www = sd_mount() && studio_on_card();
    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.task_priority = HTTPD_PRIO;   // below LVGL and ui_task: a busy upload never stalls the UI
    cfg.stack_size = 6144;
    cfg.max_open_sockets = 4;
    cfg.max_uri_handlers = 4;
    cfg.lru_purge_enable = true;
    cfg.uri_match_fn = httpd_uri_match_wildcard;
    if (httpd_start(&s_httpd, &cfg) != ESP_OK) {
        s_httpd = NULL;
        return false;
    }
    static const httpd_uri_t state = {.uri = "/api/state", .method = HTTP_GET, .handler = on_state};
    static const httpd_uri_t upload = {.uri = "/api/upload", .method = HTTP_POST, .handler = on_upload};
    static const httpd_uri_t files = {.uri = "/*", .method = HTTP_GET, .handler = on_file};
    httpd_register_uri_handler(s_httpd, &state);
    httpd_register_uri_handler(s_httpd, &upload);
    httpd_register_uri_handler(s_httpd, &files);
    touch_activity();
    pet_lock();
    g_media.studio_on_card = www;
    g_media.seq++;
    pet_unlock();
    ESP_LOGI(TAG, "web server on (Studio %s)", www ? "from the card" : "missing: built-in page");
    return true;
}

void media_server_stop(void)
{
    if (s_httpd) {
        httpd_stop(s_httpd);
        s_httpd = NULL;
        ESP_LOGI(TAG, "web server off");
    }
}
