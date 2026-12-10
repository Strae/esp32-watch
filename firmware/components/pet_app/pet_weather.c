// Network jobs for the Meteo app (fork esp32-watch, Project.md section 2). Nothing runs on its
// own: the app asks for a job (net_request), radio_task runs it between the pet's passive scans
// (net_run), with the radio on only for the job.
//   NET_SCAN  active scan: the networks shown to pick one (SSIDs only on screen, never logged)
//   NET_SYNC  join the Wi-Fi saved from the app; if the CAP changed, look it up on
//             OpenStreetMap Nominatim (coordinates and town); current weather from Open-Meteo
//             (HTTPS, certificate bundle, a small JSON reader); the RTC is set from the response's Date
//             header plus the place's UTC offset (the RTC keeps local time, watch_rtc.h).
//   NET_SERVE join the saved Wi-Fi and keep it while the Studio app is open: the web server
//             of pet_media.c runs, the app shows its address; off when the app closes, when
//             the Wi-Fi is lost for good or after SERVE_IDLE_S without requests.
// Wi-Fi, password, CAP and place are kept in NVS (namespace "watch"), the last weather too.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "esp_crt_bundle.h"
#include "esp_event.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "nvs.h"
#include "pet_media.h"
#include "pet_priv.h"
#include "pet_weather.h"

#define NVS_NS "watch"
#define CONNECT_MS 15000
#define HTTP_MS 10000
#define MIN_FREE_INTERNAL (60 * 1024)
#define BODY_MAX 2048
#define SCAN_MAX 20
#define BIT_IP BIT0
#define BIT_FAIL BIT1
#define BIT_STOP BIT2
#define SERVE_IDLE_S 600
#define USER_AGENT "esp32-watch/0.1 (personal weather watch)"

static const char *TAG = "weather";

face_weather_t g_weather;
net_state_t g_net;

static net_config_t s_cfg;           // under pet_lock()
static volatile uint8_t s_pending;   // net_job_t asked by the app
static EventGroupHandle_t s_evg;
static volatile uint8_t s_disc_reason;
static char s_body[BODY_MAX];
static size_t s_body_len;
static int64_t s_date_utc = -1;      // from the HTTP Date header
static esp_netif_t *s_sta;
static volatile bool s_serve_stop;   // the Studio app was closed

// ---------- settings (NVS) ----------

static void nvs_str(nvs_handle_t h, const char *key, char *out, size_t n)
{
    size_t len = n;
    if (nvs_get_str(h, key, out, &len) != ESP_OK) {
        out[0] = 0;
    }
}

static void cfg_save(void)
{
    net_config_t c;
    pet_lock();
    c = s_cfg;
    pet_unlock();
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) != ESP_OK) {
        ESP_LOGW(TAG, "settings not saved");
        return;
    }
    nvs_set_str(h, "ssid", c.ssid);
    nvs_set_str(h, "pass", c.pass);
    nvs_set_str(h, "cap", c.cap);
    nvs_set_str(h, "place", c.place);
    nvs_set_str(h, "lat", c.lat);
    nvs_set_str(h, "lon", c.lon);
    nvs_commit(h);
    nvs_close(h);
}

static bool configured(const net_config_t *c) { return c->ssid[0] && c->cap[0]; }

void net_config_get(net_config_t *c)
{
    pet_lock();
    *c = s_cfg;
    pet_unlock();
}

void net_config_set_wifi(const char *ssid, const char *pass)
{
    pet_lock();
    snprintf(s_cfg.ssid, sizeof(s_cfg.ssid), "%s", ssid);
    snprintf(s_cfg.pass, sizeof(s_cfg.pass), "%s", pass);
    pet_unlock();
    cfg_save();
}

void net_config_set_cap(const char *cap)
{
    pet_lock();
    if (strcmp(s_cfg.cap, cap) != 0) {
        snprintf(s_cfg.cap, sizeof(s_cfg.cap), "%s", cap);
        s_cfg.place[0] = s_cfg.lat[0] = s_cfg.lon[0] = 0;   // looked up at the next sync
    }
    pet_unlock();
    cfg_save();
}

static void cache_save(const face_weather_t *w)
{
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) != ESP_OK) {
        return;
    }
    if (nvs_set_blob(h, "wx", w, sizeof(*w)) == ESP_OK) {
        nvs_commit(h);
    }
    nvs_close(h);
}

void weather_init(void)
{
    net_config_t c = {0};
    face_weather_t w = {0};
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READONLY, &h) == ESP_OK) {
        nvs_str(h, "ssid", c.ssid, sizeof(c.ssid));
        nvs_str(h, "pass", c.pass, sizeof(c.pass));
        nvs_str(h, "cap", c.cap, sizeof(c.cap));
        nvs_str(h, "place", c.place, sizeof(c.place));
        nvs_str(h, "lat", c.lat, sizeof(c.lat));
        nvs_str(h, "lon", c.lon, sizeof(c.lon));
        size_t len = sizeof(w);
        if (nvs_get_blob(h, "wx", &w, &len) != ESP_OK || len != sizeof(w) || !w.valid) {
            memset(&w, 0, sizeof(w));
        }
        nvs_close(h);
    }
    w.place[sizeof(w.place) - 1] = 0;
    w.status = configured(&c) ? WEATHER_NEVER : WEATHER_NO_CONFIG;
    pet_lock();
    s_cfg = c;
    w.seq = g_weather.seq + 1;
    g_weather = w;
    pet_unlock();
}

// ---------- requests from the app ----------

static void set_msg(bool busy_job, net_job_t job, bool ok, const char *msg)
{
    pet_lock();
    g_net.job = busy_job ? (uint8_t)job : NET_NONE;
    g_net.ok = ok;
    snprintf(g_net.msg, sizeof(g_net.msg), "%s", msg);
    g_net.seq++;
    pet_unlock();
}

bool net_request(net_job_t job)
{
    pet_lock();
    const bool busy = g_net.job != NET_NONE;
    if (!busy) {
        g_net.job = (uint8_t)job;
        snprintf(g_net.msg, sizeof(g_net.msg), "%s", job == NET_SCAN ? "Cerco le reti..." : "Avvio...");
        if (job == NET_SERVE) {
            s_serve_stop = false;
        }
        g_net.seq++;
    }
    pet_unlock();
    if (busy) {
        return false;
    }
    s_pending = (uint8_t)job;
    pet_radio_kick();
    return true;
}

bool net_pending(void) { return s_pending != NET_NONE; }

// ---------- time ----------

// Days since 1970-01-01 for a civil date (Howard Hinnant's algorithm).
static int64_t days_from_civil(int y, int m, int d)
{
    y -= m <= 2;
    const int64_t era = (y >= 0 ? y : y - 399) / 400;
    const int64_t yoe = y - era * 400;
    const int64_t doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const int64_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

static int read_int(const char **p, int digits)
{
    int v = 0;
    for (int i = 0; i < digits; i++, (*p)++) {
        if (**p < '0' || **p > '9') {
            return -1;
        }
        v = v * 10 + (**p - '0');
    }
    return v;
}

// "Sat, 05 Dec 2026 10:26:46 GMT" (RFC 7231, fixed layout) -> seconds since the epoch (UTC), or -1.
// Hand-parsed: sscanf would pull in newlib's scanf (~10 KB of flash).
static int64_t parse_http_date(const char *s)
{
    static const char MON[] = "JanFebMarAprMayJunJulAugSepOctNovDec";
    if (strlen(s) < 25 || s[3] != ',' || s[4] != ' ') {
        return -1;
    }
    const char *p = s + 5;
    const int d = read_int(&p, 2);
    p++;
    const char *mp = NULL;
    for (int i = 0; i < 12; i++) {
        if (!strncmp(p, MON + i * 3, 3)) {
            mp = MON + i * 3;
        }
    }
    p += 4;
    const int y = read_int(&p, 4);
    p++;
    const int hh = read_int(&p, 2);
    p++;
    const int mm = read_int(&p, 2);
    p++;
    const int ss = read_int(&p, 2);
    if (!mp || d < 1 || y < 2000 || hh < 0 || mm < 0 || ss < 0) {
        return -1;
    }
    const int m = (int)(mp - MON) / 3 + 1;
    return days_from_civil(y, m, d) * 86400 + hh * 3600 + mm * 60 + ss;
}

// ---------- a small JSON reader ----------
// Only what the two replies need: find "key": after a point and read a number or a string.
// cJSON cost ~24 KB of flash for two short, fixed-shape answers.

static const char *json_key(const char *from, const char *key)
{
    if (!from) {
        return NULL;
    }
    char pat[40];
    snprintf(pat, sizeof(pat), "\"%s\"", key);
    const char *p = strstr(from, pat);
    if (!p) {
        return NULL;
    }
    p += strlen(pat);
    while (*p == ' ' || *p == ':') {
        p++;
    }
    return p;
}

// A JSON number (no exponent) in tenths, rounded: 12.85 -> 129, -3.5 -> -35.
static bool json_tenths(const char *p, int32_t *out)
{
    if (!p) {
        return false;
    }
    const bool neg = *p == '-';
    p += neg;
    if (*p < '0' || *p > '9') {
        return false;
    }
    int64_t v = 0;
    while (*p >= '0' && *p <= '9') {
        v = v * 10 + (*p++ - '0');
    }
    v *= 10;
    if (*p == '.') {
        p++;
        if (*p >= '0' && *p <= '9') {
            v += *p++ - '0';
            if (*p >= '5' && *p <= '9') {
                v++;
            }
        }
    }
    *out = (int32_t)(neg ? -v : v);
    return true;
}

static bool json_int(const char *p, int32_t *out)
{
    int32_t t;
    if (!json_tenths(p, &t)) {
        return false;
    }
    *out = t / 10;
    return true;
}

// A JSON string into out (escapes: \" \\ \/ kept, \uXXXX dropped).
static bool json_str(const char *p, char *out, size_t n)
{
    if (!p || *p != '"' || n == 0) {
        return false;
    }
    p++;
    size_t k = 0;
    while (*p && *p != '"') {
        char c = *p++;
        if (c == '\\') {
            c = *p++;
            if (c == 'u') {
                for (int i = 0; i < 4 && *p; i++) {
                    p++;
                }
                continue;
            }
            if (!c) {
                break;
            }
        }
        if (k + 1 < n) {
            out[k++] = c;
        }
    }
    out[k] = 0;
    return *p == '"';
}

// ---------- Wi-Fi ----------

static void on_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg;
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        s_disc_reason = ((wifi_event_sta_disconnected_t *)data)->reason;
        xEventGroupSetBits(s_evg, BIT_FAIL);
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        xEventGroupSetBits(s_evg, BIT_IP);
    }
}

static bool net_once(void)
{
    static bool ready;
    if (ready) {
        return true;
    }
    if (esp_netif_init() != ESP_OK) {
        return false;
    }
    const esp_err_t e = esp_event_loop_create_default();
    if (e != ESP_OK && e != ESP_ERR_INVALID_STATE) {
        return false;
    }
    s_sta = esp_netif_create_default_wifi_sta();
    if (!s_sta) {
        return false;
    }
    s_evg = xEventGroupCreate();
    if (!s_evg) {
        return false;
    }
    esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED, on_event, NULL);
    esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_event, NULL);
    ready = true;
    return true;
}

static bool wifi_up(void)
{
    ESP_LOGI(TAG, "internal RAM before Wi-Fi: %u B free, largest block %u B",
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
    if (heap_caps_get_free_size(MALLOC_CAP_INTERNAL) < MIN_FREE_INTERNAL || !net_once()) {
        ESP_LOGW(TAG, "no Wi-Fi: low internal RAM or no netif");
        return false;
    }
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    cfg.nvs_enable = 0;
    if (esp_wifi_init(&cfg) != ESP_OK) {
        return false;
    }
    if (esp_wifi_set_storage(WIFI_STORAGE_RAM) != ESP_OK || esp_wifi_set_mode(WIFI_MODE_STA) != ESP_OK ||
        esp_wifi_start() != ESP_OK) {
        esp_wifi_deinit();
        return false;
    }
    return true;
}

static void wifi_down(void)
{
    esp_wifi_disconnect();
    esp_wifi_stop();
    esp_wifi_deinit();
}

// 0 connected, else a message for the app.
static const char *wifi_connect(const net_config_t *c)
{
    wifi_config_t wc = {0};
    memcpy(wc.sta.ssid, c->ssid, strnlen(c->ssid, sizeof(wc.sta.ssid)));             // 32 bytes, no NUL needed
    memcpy(wc.sta.password, c->pass, strnlen(c->pass, sizeof(wc.sta.password) - 1));
    xEventGroupClearBits(s_evg, BIT_IP | BIT_FAIL);
    s_disc_reason = 0;
    if (esp_wifi_set_config(WIFI_IF_STA, &wc) != ESP_OK || esp_wifi_connect() != ESP_OK) {
        return N_("Errore del Wi-Fi");
    }
    const EventBits_t bits = xEventGroupWaitBits(s_evg, BIT_IP | BIT_FAIL, pdTRUE, pdFALSE, pdMS_TO_TICKS(CONNECT_MS));
    if (bits & BIT_IP) {
        return NULL;
    }
    ESP_LOGW(TAG, "Wi-Fi not connected (reason %u)", (unsigned)s_disc_reason);
    switch (s_disc_reason) {
    case WIFI_REASON_NO_AP_FOUND: return N_("Rete non trovata");
    case WIFI_REASON_AUTH_FAIL:
    case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_MIC_FAILURE: return N_("Password errata?");
    default: return (bits & BIT_FAIL) ? N_("Connessione non riuscita") : N_("Il Wi-Fi non risponde");
    }
}

// ---------- HTTP ----------

static esp_err_t on_http(esp_http_client_event_t *evt)
{
    if (evt->event_id == HTTP_EVENT_ON_HEADER && evt->header_key && !strcasecmp(evt->header_key, "Date")) {
        s_date_utc = parse_http_date(evt->header_value);
    } else if (evt->event_id == HTTP_EVENT_ON_DATA && evt->data_len > 0) {
        const size_t n = (size_t)evt->data_len;
        if (s_body_len + n < BODY_MAX) {
            memcpy(s_body + s_body_len, evt->data, n);
            s_body_len += n;
        }
    }
    return ESP_OK;
}

// GET into s_body (NUL-terminated). False on any error.
static bool http_body(const char *url)
{
    esp_http_client_config_t cfg = {
        .url = url,
        .event_handler = on_http,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .timeout_ms = HTTP_MS,
        .user_agent = USER_AGENT,   // Nominatim's usage policy asks for one
    };
    s_body_len = 0;
    s_date_utc = -1;
    esp_http_client_handle_t c = esp_http_client_init(&cfg);
    if (!c) {
        return false;
    }
    const esp_err_t err = esp_http_client_perform(c);
    const int code = esp_http_client_get_status_code(c);
    esp_http_client_cleanup(c);
    if (err != ESP_OK || code != 200) {
        ESP_LOGW(TAG, "HTTP: %s, status %d", esp_err_to_name(err), code);
        return false;
    }
    s_body[s_body_len] = 0;
    return true;
}

// UTF-8 -> what the pixel fonts can show: Italian accented vowels lose the accent, other
// non-ASCII characters are dropped.
static void ascii_fold(const char *in, char *out, size_t n)
{
    static const struct { const char *u; char a; } MAP[] = {
        {"à", 'a'}, {"á", 'a'}, {"è", 'e'}, {"é", 'e'}, {"ì", 'i'}, {"í", 'i'}, {"ò", 'o'}, {"ó", 'o'},
        {"ù", 'u'}, {"ú", 'u'}, {"ü", 'u'}, {"ö", 'o'}, {"ä", 'a'}, {"À", 'A'}, {"È", 'E'}, {"É", 'E'},
    };
    size_t k = 0;
    while (*in && k + 1 < n) {
        if ((unsigned char)*in < 0x80) {
            out[k++] = *in++;
            continue;
        }
        bool hit = false;
        for (size_t i = 0; i < sizeof(MAP) / sizeof(MAP[0]); i++) {
            const size_t l = strlen(MAP[i].u);
            if (!strncmp(in, MAP[i].u, l)) {
                out[k++] = MAP[i].a;
                in += l;
                hit = true;
                break;
            }
        }
        if (!hit) {
            in++;
            while ((*in & 0xc0) == 0x80) {
                in++;
            }
        }
    }
    out[k] = 0;
}

// CAP -> coordinates and town (OpenStreetMap Nominatim, one request per CAP change).
static const char *lookup_cap(net_config_t *c)
{
    char url[200];
    snprintf(url, sizeof(url),
             "https://nominatim.openstreetmap.org/search?postalcode=%s&country=it&format=jsonv2"
             "&addressdetails=1&limit=1",
             c->cap);
    if (!http_body(url)) {
        return N_("Ricerca del CAP non riuscita");
    }
    // [{"lat":"41.89","lon":"12.49",...,"address":{"city":"Roma",...}}]
    char lat[16], lon[16];
    if (!json_str(json_key(s_body, "lat"), lat, sizeof(lat)) || !json_str(json_key(s_body, "lon"), lon, sizeof(lon))) {
        return N_("CAP non trovato");
    }
    snprintf(c->lat, sizeof(c->lat), "%.8s", lat);
    snprintf(c->lon, sizeof(c->lon), "%.8s", lon);
    const char *ad = json_key(s_body, "address");
    static const char *const KEYS[] = {"city", "town", "village", "municipality", "county"};
    char raw[64];
    c->place[0] = 0;
    for (size_t i = 0; i < sizeof(KEYS) / sizeof(KEYS[0]) && !c->place[0]; i++) {
        if (json_str(json_key(ad, KEYS[i]), raw, sizeof(raw))) {
            ascii_fold(raw, c->place, sizeof(c->place));
        }
    }
    if (!c->place[0]) {
        snprintf(c->place, sizeof(c->place), "CAP %s", c->cap);
    }
    return NULL;
}

// Current weather into w; the place's UTC offset into *off.
static bool get_weather(const net_config_t *c, face_weather_t *w, int *off)
{
    char url[256];
    snprintf(url, sizeof(url),
             "https://api.open-meteo.com/v1/forecast?latitude=%s&longitude=%s"
             "&current=temperature_2m,weather_code,is_day&timezone=auto",
             c->lat, c->lon);
    if (!http_body(url)) {
        return false;
    }
    // {...,"utc_offset_seconds":3600,...,"current":{...,"temperature_2m":12.8,"weather_code":2,"is_day":1}}
    // ("current_units" comes first and has the same keys as strings: search after "current":{)
    const char *cur = strstr(s_body, "\"current\":{");
    int32_t t10, code, day, uo;
    if (!cur || !json_tenths(json_key(cur, "temperature_2m"), &t10) || !json_int(json_key(cur, "weather_code"), &code) ||
        !json_int(json_key(cur, "is_day"), &day) || !json_int(json_key(s_body, "utc_offset_seconds"), &uo)) {
        ESP_LOGW(TAG, "unexpected weather reply");
        return false;
    }
    w->temp10 = (int16_t)t10;
    w->code = (uint8_t)code;
    w->is_day = day != 0;
    *off = (int)uo;
    return true;
}

// ---------- jobs ----------

static int ap_cmp(const void *a, const void *b)
{
    return ((const wifi_ap_record_t *)b)->rssi - ((const wifi_ap_record_t *)a)->rssi;
}

static void job_scan(void)
{
    if (!wifi_up()) {
        set_msg(false, NET_SCAN, false, N_("Wi-Fi non disponibile"));
        return;
    }
    static wifi_ap_record_t rec[SCAN_MAX];
    uint16_t n = SCAN_MAX;
    const wifi_scan_config_t sc = {.show_hidden = false, .scan_type = WIFI_SCAN_TYPE_ACTIVE};
    const bool ok = esp_wifi_scan_start(&sc, true) == ESP_OK && esp_wifi_scan_get_ap_records(&n, rec) == ESP_OK;
    wifi_down();
    if (!ok) {
        set_msg(false, NET_SCAN, false, N_("Ricerca non riuscita"));
        return;
    }
    qsort(rec, n, sizeof(rec[0]), ap_cmp);
    pet_lock();
    g_net.n_aps = 0;
    for (uint16_t i = 0; i < n && g_net.n_aps < NET_MAX_APS; i++) {
        const char *ssid = (const char *)rec[i].ssid;
        bool dup = !ssid[0];
        for (int k = 0; k < g_net.n_aps && !dup; k++) {
            dup = !strcmp(g_net.aps[k].ssid, ssid);
        }
        if (dup) {
            continue;
        }
        net_ap_t *a = &g_net.aps[g_net.n_aps++];
        snprintf(a->ssid, sizeof(a->ssid), "%s", ssid);
        a->rssi = rec[i].rssi;
        a->open = rec[i].authmode == WIFI_AUTH_OPEN;
    }
    const int found = g_net.n_aps;
    pet_unlock();
    ESP_LOGI(TAG, "network list: %d networks", found);   // names only on screen
    set_msg(false, NET_SCAN, true, found ? N_("Scegli la tua rete") : N_("Nessuna rete trovata"));
}

static void job_sync(void)
{
    net_config_t c;
    net_config_get(&c);
    if (!c.ssid[0]) {
        set_msg(false, NET_SYNC, false, N_("Prima scegli la rete Wi-Fi"));
        return;
    }
    if (!c.cap[0]) {
        set_msg(false, NET_SYNC, false, N_("Prima imposta il CAP"));
        return;
    }
    face_weather_t w;
    pet_lock();
    w = g_weather;
    pet_unlock();
    int off = 0;
    const char *err = NULL;
    bool geo_new = false;

    set_msg(true, NET_SYNC, false, N_("Connessione al Wi-Fi..."));
    if (!wifi_up()) {
        err = N_("Wi-Fi non disponibile");
    } else {
        err = wifi_connect(&c);
        if (!err && !c.lat[0]) {
            set_msg(true, NET_SYNC, false, N_("Cerco il CAP..."));
            err = lookup_cap(&c);
            geo_new = !err;
        }
        if (!err) {
            set_msg(true, NET_SYNC, false, N_("Scarico meteo e ora..."));
            if (!get_weather(&c, &w, &off)) {
                err = N_("Meteo non disponibile, riprova");
            } else if (s_date_utc > 0) {
                pet_clock_set_local(s_date_utc + off);
            }
        }
        ESP_LOGI(TAG, "internal min free %u B", (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL));
        wifi_down();
    }
    if (geo_new) {
        pet_lock();
        if (!strcmp(s_cfg.cap, c.cap)) {   // not changed meanwhile
            memcpy(s_cfg.place, c.place, sizeof(c.place));
            memcpy(s_cfg.lat, c.lat, sizeof(c.lat));
            memcpy(s_cfg.lon, c.lon, sizeof(c.lon));
        }
        pet_unlock();
        cfg_save();
    }
    if (!err) {
        w.valid = true;
        w.status = WEATHER_OK;
        w.updated_local_s = watch_time_local();
        snprintf(w.place, sizeof(w.place), "%s", c.place);
        ESP_LOGI(TAG, "%s: %d.%d C, code %u, %s", w.place, w.temp10 / 10, (w.temp10 < 0 ? -w.temp10 : w.temp10) % 10,
                 w.code, w.is_day ? "day" : "night");
    } else {
        w.status = WEATHER_ERROR;
        ESP_LOGW(TAG, "sync: %s", err);
    }
    pet_lock();
    w.seq = g_weather.seq + 1;
    g_weather = w;
    pet_unlock();
    if (!err) {
        cache_save(&w);
    }
    set_msg(false, NET_SYNC, !err, err ? err : N_("Fatto: meteo e ora aggiornati"));
}

void net_serve_stop(void)
{
    s_serve_stop = true;
    if (s_evg) {
        xEventGroupSetBits(s_evg, BIT_STOP);
    }
}

static void set_url(void)
{
    esp_netif_ip_info_t ip = {0};
    esp_netif_get_ip_info(s_sta, &ip);
    pet_lock();
    snprintf(g_net.url, sizeof(g_net.url), "http://" IPSTR, IP2STR(&ip.ip));
    g_net.seq++;
    pet_unlock();
    ESP_LOGI(TAG, "Studio server at " IPSTR, IP2STR(&ip.ip));   // a LAN address, shown on screen anyway
}

static void job_serve(void)
{
    net_config_t c;
    net_config_get(&c);
    if (!c.ssid[0]) {
        set_msg(false, NET_SERVE, false, N_("Prima scegli il Wi-Fi nell'app Meteo"));
        return;
    }
    set_msg(true, NET_SERVE, false, N_("Connessione al Wi-Fi..."));
    if (s_serve_stop || !wifi_up()) {
        set_msg(false, NET_SERVE, false, s_serve_stop ? "" : N_("Wi-Fi non disponibile"));
        return;
    }
    const char *err = wifi_connect(&c);
    if (!err && !s_serve_stop) {
        esp_wifi_set_ps(WIFI_PS_NONE);   // uploads at full speed; the screen is on anyway
        set_url();
        if (!media_server_start()) {
            err = N_("Server non avviato");
        } else {
            pet_lock();
            g_net.serving = true;
            pet_unlock();
            set_msg(true, NET_SERVE, true, N_("Pronto"));
            while (!s_serve_stop) {
                const EventBits_t b = xEventGroupWaitBits(s_evg, BIT_FAIL | BIT_STOP, pdTRUE, pdFALSE, pdMS_TO_TICKS(1000));
                if ((b & BIT_FAIL) && !s_serve_stop) {
                    set_msg(true, NET_SERVE, false, N_("Wi-Fi perso, riconnessione..."));
                    err = wifi_connect(&c);
                    if (err) {
                        break;
                    }
                    set_url();
                    set_msg(true, NET_SERVE, true, N_("Pronto"));
                }
                if (media_server_idle_s() >= SERVE_IDLE_S) {
                    err = N_("Spento: 10 minuti senza uso");
                    break;
                }
            }
            media_server_stop();
        }
    }
    pet_lock();
    g_net.serving = false;
    g_net.url[0] = 0;
    pet_unlock();
    ESP_LOGI(TAG, "internal min free %u B", (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL));
    wifi_down();
    set_msg(false, NET_SERVE, !err, err ? err : N_("Server spento"));
}

void net_run(void)
{
    const uint8_t job = s_pending;
    s_pending = NET_NONE;
    if (job == NET_SCAN) {
        job_scan();
    } else if (job == NET_SYNC) {
        job_sync();
    } else if (job == NET_SERVE) {
        job_serve();
    }
}
