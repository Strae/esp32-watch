// Watch face (fork esp32-watch, Project.md section 2): a big digital clock, the weather and a
// PNG wallpaper. It is the home screen; a swipe left opens the Apps menu (pet_ui_shell.c).
// Everything but the small info line is one opaque RGB565 image in PSRAM: the wallpaper
// (a JPEG decoded once with TJpgDec, the copy inside LVGL), the dark weather panel, the clock (5x9 pixel digits
// scaled 13x, with a shadow), the weather icon and the temperature, composed in C once a
// minute or when the weather changes. LVGL then only copies one image: no alpha blending,
// layers or transforms, so the swipe to Apps and the touch stay smooth.
// Weather comes from pet_weather.c (Open-Meteo) through g_weather. Runs in tools/uisim.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "fonts/pet_fonts.h"
#include "lvgl.h"
#include "pet_gfx.h"
#include "pet_priv.h"
#include "src/libs/tjpgd/lv_tjpgd.h"
#include "src/libs/tjpgd/tjpgd.h"

#define SCR_W 410
#define SCR_H 502
#define DIG_W 5
#define DIG_H 9
#define CELL 13                      // pixels per digit cell
#define SHADOW 6
#define CLK_W (4 * DIG_W * CELL + CELL + 4 * CELL + SHADOW)   // 4 digits, colon, 4 gaps
#define CLK_H (DIG_H * CELL + SHADOW)
#define CLK_Y 50
#define WX_Y 366      // bottom of the screen: the middle stays free for the photo
#define WX_ICON 12
#define WX_SCALE 5
#define WX_X 50
#define WX_W 310
#define WX_H 116
#define WX_R 18
#define T_CELL 5                     // temperature digits: 5x9 cells of 5 px
#define INK 0xf4f4f4
#define DARK 0x1a1c2c

static const char *TAG = "face";

static const char *const DIGITS[10][DIG_H] = {
    {".###.", "#...#", "#...#", "#...#", "#...#", "#...#", "#...#", "#...#", ".###."},
    {"..#..", ".##..", "#.#..", "..#..", "..#..", "..#..", "..#..", "..#..", "#####"},
    {".###.", "#...#", "....#", "....#", "...#.", "..#..", ".#...", "#....", "#####"},
    {".###.", "#...#", "....#", "....#", "..##.", "....#", "....#", "#...#", ".###."},
    {"...#.", "..##.", ".#.#.", "#..#.", "#..#.", "#####", "...#.", "...#.", "...#."},
    {"#####", "#....", "#....", "####.", "....#", "....#", "....#", "#...#", ".###."},
    {".###.", "#....", "#....", "####.", "#...#", "#...#", "#...#", "#...#", ".###."},
    {"#####", "....#", "....#", "...#.", "...#.", "..#..", "..#..", "..#..", "..#.."},
    {".###.", "#...#", "#...#", "#...#", ".###.", "#...#", "#...#", "#...#", ".###."},
    {".###.", "#...#", "#...#", "#...#", ".####", "....#", "....#", "....#", ".###."},
};

// Weather icons, 12x12 pixel art. Keys: s sun, y sun light, m moon, c cloud, d cloud shadow,
// b rain, w snow, z lightning, f fog, q question mark.
typedef enum { WX_SUN, WX_MOON, WX_CLOUD, WX_SUN_CLOUD, WX_MOON_CLOUD, WX_FOG, WX_RAIN, WX_SNOW, WX_STORM, WX_UNKNOWN } wx_icon_t;
static const char *const WX[][WX_ICON] = {
    [WX_SUN] = {".....s......", "..s..s..s...", "...s.s.s....", "....yyy.....", ".s.yyyyy.s..", "sssyyyyysss.",
                ".s.yyyyy.s..", "....yyy.....", "...s.s.s....", "..s..s..s...", ".....s......", "............"},
    [WX_MOON] = {"....mmm.....", "...mm.......", "..mm........", ".mm.........", ".mm.........", ".mm.........",
                 ".mm.........", "..mm........", "...mm...m...", "....mmmm....", "............", "............"},
    [WX_CLOUD] = {"............", "............", "....ccc.....", "...ccccc....", "..cccccccc..", ".ccccccccccc",
                  "ccccccccccc.", "cccccccccccc", ".dddddddddd.", "............", "............", "............"},
    [WX_SUN_CLOUD] = {"..s.....s...", "...s...s....", "....yyy.....", "...yyyyy....", "ss.yyyccc...", "...yycccccc.",
                      "...ccccccccc", "..cccccccccc", "..cccccccccc", "...ddddddddd", "............", "............"},
    [WX_MOON_CLOUD] = {"...mmm......", "..mm........", ".mm.........", ".mm...ccc...", ".mm..ccccc..", "..mmccccccc.",
                       "...ccccccccc", "..cccccccccc", "..cccccccccc", "...ddddddddd", "............", "............"},
    [WX_FOG] = {"............", "............", "ffffffff....", "............", "..ffffffffff", "............",
                "ffffffffff..", "............", "...fffffffff", "............", "fffffff.....", "............"},
    [WX_RAIN] = {"....ccc.....", "...ccccc....", "..cccccccc..", ".ccccccccccc", "cccccccccccc", ".dddddddddd.",
                 "..b...b...b.", ".b...b...b..", "............", "...b...b...b", "..b...b...b.", "............"},
    [WX_SNOW] = {"....ccc.....", "...ccccc....", "..cccccccc..", ".ccccccccccc", "cccccccccccc", ".dddddddddd.",
                 "............", ".w...w...w..", "www.www.www.", ".w...w...w..", "............", "............"},
    [WX_STORM] = {"....ddd.....", "...ddddd....", "..dddddddd..", ".ddddddddddd", "dddddddddddd", ".dddzzddddd.",
                  "....zz......", "...zzzz.....", ".....zz.....", "....zz......", "...z........", "............"},
    [WX_UNKNOWN] = {"....qqqq....", "...qq..qq...", "........qq..", ".......qq...", "......qq....", ".....qq.....",
                    ".....qq.....", "............", ".....qq.....", ".....qq.....", "............", "............"},
};

static lv_obj_t *s_scr, *s_img, *s_wx_info, *s_batt_lbl;
static uint16_t *s_wall, *s_px;      // decoded wallpaper; the composed screen
static lv_image_dsc_t s_dsc;
static int s_shown_min = -1;
static uint32_t s_shown_wx = 0xffffffffu;
static int s_shown_batt = -1000;   // battery signature drawn (batt_sig)

// ---------- drawing into s_px ----------

static inline uint16_t blend565(uint16_t d, uint32_t rgb, unsigned a)
{
    const int dr = (d >> 11) << 3, dg = ((d >> 5) & 63) << 2, db = (d & 31) << 3;
    const int r = (rgb >> 16) & 255, g = (rgb >> 8) & 255, b = rgb & 255, k = (int)a;
    return pet_rgb565((uint32_t)(dr + (r - dr) * k / 255) << 16 | (uint32_t)(dg + (g - dg) * k / 255) << 8 |
                      (uint32_t)(db + (b - db) * k / 255));
}

static void rect(int x0, int y0, int w, int h, uint32_t rgb, unsigned a)
{
    const uint16_t v = pet_rgb565(rgb);
    for (int y = y0 < 0 ? 0 : y0; y < y0 + h && y < SCR_H; y++) {
        uint16_t *row = s_px + (size_t)y * SCR_W;
        for (int x = x0 < 0 ? 0 : x0; x < x0 + w && x < SCR_W; x++) {
            row[x] = a >= 255 ? v : blend565(row[x], rgb, a);
        }
    }
}

// Pixel-art glyph: '#' cells of `cell` px.
static void glyph(int x0, int y0, const char *const *rows, int w, int h, int cell, uint32_t rgb, unsigned a)
{
    for (int r = 0; r < h; r++) {
        for (int c = 0; c < w; c++) {
            if (rows[r][c] == '#') {
                rect(x0 + c * cell, y0 + r * cell, cell, cell, rgb, a);
            }
        }
    }
}

static void panel(void)
{
    // rounded dark panel at 80%, readable on any wallpaper
    for (int y = 0; y < WX_H; y++) {
        int inset = 0;
        const int dy = y < WX_R ? WX_R - y : y >= WX_H - WX_R ? y - (WX_H - WX_R - 1) : 0;
        while (inset < WX_R && (WX_R - inset) * (WX_R - inset) + dy * dy > WX_R * WX_R) {
            inset++;
        }
        if (dy == 0) {
            inset = 0;
        }
        rect(WX_X + inset, WX_Y + y, WX_W - 2 * inset, 1, DARK, 204);
    }
}

static void clock_digits(int hh, int mm)
{
    static const char *const COLON[DIG_H] = {".", ".", "#", ".", ".", ".", "#", ".", "."};
    const int d[4] = {hh / 10, hh % 10, mm / 10, mm % 10};
    const int x0 = (SCR_W - (CLK_W - SHADOW)) / 2;
    for (int pass = 0; pass < 2; pass++) {   // shadow first, then the digits on top
        const int off = pass ? 0 : SHADOW;
        int x = x0;
        for (int i = 0; i < 4; i++) {
            glyph(x + off, CLK_Y + off, DIGITS[d[i]], DIG_W, DIG_H, CELL, pass ? INK : DARK, pass ? 255 : 176);
            x += DIG_W * CELL + CELL;
            if (i == 1) {
                glyph(x + off, CLK_Y + off, COLON, 1, DIG_H, CELL, pass ? INK : DARK, pass ? 255 : 176);
                x += 2 * CELL;
            }
        }
    }
}

static void icon(wx_icon_t ic, int x0, int y0)
{
    static const struct { char k; uint32_t c; } PAL[] = {
        {'s', 0xffcd75}, {'y', 0xffe49b}, {'m', 0xf4f4f4}, {'c', 0xf4f4f4}, {'d', 0x94b0c2},
        {'b', 0x41a6f6}, {'w', 0xf4f4f4}, {'z', 0xffcd75}, {'f', 0xc5dbe6}, {'q', 0x94b0c2},
    };
    for (int r = 0; r < WX_ICON; r++) {
        for (int c = 0; c < WX_ICON; c++) {
            for (size_t p = 0; p < sizeof(PAL) / sizeof(PAL[0]); p++) {
                if (PAL[p].k == WX[ic][r][c]) {
                    rect(x0 + c * WX_SCALE, y0 + r * WX_SCALE, WX_SCALE, WX_SCALE, PAL[p].c, 255);
                }
            }
        }
    }
}

// "-12°" / "--°" in pixel digits.
static void temperature(int x, int y, bool valid, int t)
{
    static const char *const MINUS[DIG_H] = {".....", ".....", ".....", ".....", "#####", ".....", ".....", ".....", "....."};
    static const char *const DEG[3] = {"###", "#.#", "###"};
    const int adv = (DIG_W + 1) * T_CELL;
    if (!valid) {
        glyph(x, y, MINUS, DIG_W, DIG_H, T_CELL, INK, 255);
        glyph(x + adv, y, MINUS, DIG_W, DIG_H, T_CELL, INK, 255);
        x += 2 * adv;
    } else {
        if (t < 0) {
            glyph(x, y, MINUS, DIG_W, DIG_H, T_CELL, INK, 255);
            x += adv;
            t = -t;
        }
        char b[8];
        snprintf(b, sizeof(b), "%d", t > 999 ? 999 : t);
        for (const char *c = b; *c; c++) {
            glyph(x, y, DIGITS[*c - '0'], DIG_W, DIG_H, T_CELL, INK, 255);
            x += adv;
        }
    }
    glyph(x, y, DEG, 3, 3, T_CELL, INK, 255);
}

// ---------- battery (one row at the top: icon, then the text) ----------

#define BATT_CELL 4
#define BATT_Y 10
#define BATT_RIGHT (SCR_W / 2 - 6)   // the icon ends here, the text starts at SCR_W / 2 + 6
#define GREEN 0x38b764
#define AMBER 0xffcd75
#define RED 0xef7d57

static int batt_sig(int pct, bool usb, bool chg) { return pct * 4 + (usb ? 2 : 0) + (chg ? 1 : 0); }

static uint32_t batt_color(int pct, bool chg)
{
    return chg ? GREEN : pct <= 15 ? RED : pct <= 30 ? AMBER : GREEN;
}

// 12x7-cell battery with a nub, filled to pct; a bolt while charging. Without a battery
// (powered by USB only) a plug.
static void battery(int pct, bool usb, bool chg)
{
    static const char *const BODY[7] = {
        "############.", "#..........#.", "#..........##", "#..........##", "#..........##", "#..........#.", "############.",
    };
    static const char *const BOLT[7] = {"....##", "...##.", "..##..", ".#####", "..##..", ".##...", "##...."};
    static const char *const PLUG[7] = {".#...#.", ".#...#.", "#######", "#######", ".#####.", "..###..", "...#..."};
    if (pct < 0) {
        glyph(BATT_RIGHT - 7 * BATT_CELL, BATT_Y, PLUG, 7, 7, BATT_CELL, usb ? INK : 0x94b0c2, 255);
        return;
    }
    const int x0 = BATT_RIGHT - 13 * BATT_CELL;
    rect(x0 + BATT_CELL, BATT_Y + BATT_CELL, 10 * BATT_CELL, 5 * BATT_CELL, DARK, 160);   // readable on the sky
    const int fill = (pct * 10 + 50) / 100;   // cells of 10
    rect(x0 + BATT_CELL, BATT_Y + BATT_CELL, (fill < 1 && pct > 0 ? 1 : fill) * BATT_CELL, 5 * BATT_CELL,
         batt_color(pct, chg), 255);
    glyph(x0, BATT_Y, BODY, 13, 7, BATT_CELL, pct <= 15 && !chg ? RED : INK, 255);
    if (chg) {
        glyph(x0 + 3 * BATT_CELL, BATT_Y, BOLT, 6, 7, BATT_CELL, 0xffe49b, 255);
    }
}

static void battery_text(int pct, bool usb, bool chg)
{
    char b[40];
    if (pct < 0) {
        snprintf(b, sizeof(b), "%s", usb ? T("Alimentato da USB") : T("Batteria ?"));
    } else if (chg) {
        snprintf(b, sizeof(b), T("%d%% - in carica"), pct);
    } else if (usb) {
        snprintf(b, sizeof(b), pct >= 95 ? T("%d%% - carica") : T("%d%% - USB, non in carica"), pct);
    } else {
        snprintf(b, sizeof(b), "%d%%", pct);
    }
    lv_label_set_text(s_batt_lbl, b);
    lv_obj_set_style_text_color(s_batt_lbl, lv_color_hex(pct >= 0 && pct <= 15 && !chg ? RED : INK), 0);
}

// ---------- weather ----------

// The Meteo app's icon (pet_ui_shell.c): the sun-and-cloud pixel art on a plain background.
void face_icon_rgb565(int scale, uint16_t bg565, uint16_t *out)
{
    static const struct { char k; uint32_t c; } PAL[] = {{'s', 0xffcd75}, {'y', 0xffe49b}, {'c', 0xf4f4f4}, {'d', 0x94b0c2}};
    const int n = WX_ICON * scale;
    for (int i = 0; i < n * n; i++) {
        out[i] = bg565;
    }
    for (int r = 0; r < WX_ICON; r++) {
        for (int c = 0; c < WX_ICON; c++) {
            for (size_t p = 0; p < sizeof(PAL) / sizeof(PAL[0]); p++) {
                if (PAL[p].k != WX[WX_SUN_CLOUD][r][c]) {
                    continue;
                }
                for (int y = 0; y < scale; y++) {
                    for (int x = 0; x < scale; x++) {
                        out[(r * scale + y) * n + c * scale + x] = pet_rgb565(PAL[p].c);
                    }
                }
            }
        }
    }
}

static wx_icon_t icon_for(int code, bool day)
{
    if (code == 0 || code == 1) return day ? WX_SUN : WX_MOON;         // sereno, quasi sereno
    if (code == 2) return day ? WX_SUN_CLOUD : WX_MOON_CLOUD;          // parzialmente nuvoloso
    if (code == 3) return WX_CLOUD;                                     // coperto
    if (code == 45 || code == 48) return WX_FOG;
    if ((code >= 51 && code <= 67) || (code >= 80 && code <= 82)) return WX_RAIN;
    if ((code >= 71 && code <= 77) || code == 85 || code == 86) return WX_SNOW;
    if (code >= 95) return WX_STORM;
    return WX_UNKNOWN;
}

static const char *wx_name(int code)
{
    if (code == 0) return T("Sereno");
    if (code == 1) return T("Quasi sereno");
    if (code == 2) return T("Poco nuvoloso");
    if (code == 3) return T("Coperto");
    if (code == 45 || code == 48) return T("Nebbia");
    if (code >= 51 && code <= 57) return T("Pioviggine");
    if ((code >= 61 && code <= 67) || (code >= 80 && code <= 82)) return T("Pioggia");
    if ((code >= 71 && code <= 77) || code == 85 || code == 86) return T("Neve");
    if (code >= 95) return T("Temporale");
    return "";
}

static void compose(int64_t now_local, int min)
{
    face_weather_t w;
    pet_lock();
    w = g_weather;
    pet_unlock();

    if (s_wall) {
        memcpy(s_px, s_wall, (size_t)SCR_W * SCR_H * 2);
    } else {
        rect(0, 0, SCR_W, SCR_H, DARK, 255);
    }
    clock_digits(min / 60, min % 60);
    panel();
    const int pct = g_batt_pct;
    const bool usb = g_usb, chg = g_batt_charging;
    s_shown_batt = batt_sig(pct, usb, chg);
    battery(pct, usb, chg);
    battery_text(pct, usb, chg);

    char b[128];
    const int t = w.temp10 >= 0 ? (w.temp10 + 5) / 10 : -((-w.temp10 + 5) / 10);
    icon(w.valid ? icon_for(w.code, w.is_day) : WX_UNKNOWN, WX_X + 34, WX_Y + 10);
    temperature(WX_X + 132, WX_Y + 14, w.valid, t);
    if (w.valid) {
        // updated by hand from the Meteo app: the time of the last sync, with the date if older
        const time_t tt = (time_t)w.updated_local_s, tn = (time_t)now_local;
        struct tm tm, tmn;
        gmtime_r(&tt, &tm);   // the clock keeps local time (watch_rtc)
        gmtime_r(&tn, &tmn);
        char when[40];
        if (tm.tm_yday == tmn.tm_yday && tm.tm_year == tmn.tm_year) {
            snprintf(when, sizeof(when), "%02d:%02d", tm.tm_hour, tm.tm_min);
        } else {
            snprintf(when, sizeof(when), "%02d/%02d %02d:%02d", tm.tm_mday, tm.tm_mon + 1, tm.tm_hour, tm.tm_min);
        }
        snprintf(b, sizeof(b), T("%s - %s\nagg. %s - Open-Meteo"), w.place, wx_name(w.code), when);
    } else {
        snprintf(b, sizeof(b), "%s", w.status == WEATHER_NO_CONFIG ? T("Configura Wi-Fi e CAP\nnell'app Meteo")
                                                                 : T("Nessun dato: app Meteo,\nSincronizza"));
    }
    lv_label_set_text(s_wx_info, b);
    lv_obj_invalidate(s_img);
}

// ---------- screen ----------

static void update(void)
{
    if (!s_px) {
        return;
    }
    const int64_t now = watch_time_local();
    const int min = (int)((now / 60) % (24 * 60));
    pet_lock();
    const uint32_t seq = g_weather.seq;
    pet_unlock();
    // redraw when the minute changes, new weather arrives or the battery changes
    const uint32_t sig = seq * 1440u + (uint32_t)min;
    if (min != s_shown_min || sig != s_shown_wx || batt_sig(g_batt_pct, g_usb, g_batt_charging) != s_shown_batt) {
        s_shown_min = min;
        s_shown_wx = sig;
        compose(now, min);
    }
}

static void tick_cb(lv_timer_t *t)
{
    (void)t;
    if (lv_screen_active() == s_scr) {
        update();
    }
}

// ---------- wallpaper (JPEG) ----------

#define VEIL 179   // brightness kept, of 256

#define JPEG_POOL 4096
#define JPEG_MAX_PX (24u * 1000 * 1000)   // larger photos take too long to decode on the watch

typedef struct {
    const uint8_t *data;
    size_t len, pos;
    int ox, oy;     // crop: decoded pixel (ox, oy) (after `step`) lands on the screen's top-left
    int step;       // keep one pixel in step x step: a large photo is shrunk to fill the screen
    uint16_t *out;  // SCR_W x SCR_H
} jpeg_in_t;

static size_t jpeg_read(JDEC *jd, uint8_t *buf, size_t n)
{
    jpeg_in_t *in = jd->device;
    if (n > in->len - in->pos) {
        n = in->len - in->pos;
    }
    if (buf) {
        memcpy(buf, in->data + in->pos, n);
    }
    in->pos += n;
    return n;
}

// One decoded block (B, G, R bytes in LVGL's copy of TJpgDec) into in->out, cropped.
static int jpeg_write(JDEC *jd, void *bitmap, JRECT *r)
{
    const jpeg_in_t *in = jd->device;
    const int step = in->step;
    const uint8_t *row = bitmap;
    const int bw = r->right - r->left + 1;
    for (int y = r->top; y <= r->bottom; y++, row += bw * 3) {
        if (y % step) {
            continue;
        }
        const int sy = y / step - in->oy;
        if (sy < 0 || sy >= SCR_H) {
            continue;
        }
        const uint8_t *p = row;
        for (int x = r->left; x <= r->right; x++, p += 3) {
            if (x % step) {
                continue;
            }
            const int sx = x / step - in->ox;
            if (sx >= 0 && sx < SCR_W) {
                // a 30% dark veil keeps the white clock and text readable on any photo
                in->out[sy * SCR_W + sx] = pet_rgb565((uint32_t)(p[2] * VEIL >> 8) << 16 |
                                                      (uint32_t)(p[1] * VEIL >> 8) << 8 | (uint32_t)(p[0] * VEIL >> 8));
            }
        }
    }
    return 1;
}

// A baseline JPEG into out (SCR_W x SCR_H RGB565), centred crop, with the veil. Any task:
// the decoder's work area is on the heap. Used for the face and for Galleria's preview.
bool face_decode_jpeg(const uint8_t *data, size_t len, uint16_t *out)
{
    JDEC *jd = malloc(sizeof(JDEC));
    void *pool = malloc(JPEG_POOL);
    JRESULT rc = JDR_MEM1;
    if (jd && pool) {
        jpeg_in_t in = {.data = data, .len = len, .step = 1, .out = out};
        rc = jd_prepare(jd, jpeg_read, pool, JPEG_POOL, &in);
        if (rc == JDR_OK && (uint32_t)jd->width * jd->height > JPEG_MAX_PX) {
            rc = JDR_FMT3;
        }
        if (rc == JDR_OK) {
            const int sw = jd->width / SCR_W, sh = jd->height / SCR_H;
            in.step = sw < sh ? sw : sh;
            if (in.step < 1) {
                in.step = 1;
            }
            in.ox = ((int)jd->width / in.step - SCR_W) / 2;   // centred crop, dark where the JPEG is smaller
            in.oy = ((int)jd->height / in.step - SCR_H) / 2;
            const uint16_t dark = pet_rgb565(DARK);
            for (int i = 0; i < SCR_W * SCR_H; i++) {
                out[i] = dark;
            }
            rc = jd_decomp(jd, jpeg_write, 0);
            if (rc == JDR_OK) {
                ESP_LOGI(TAG, "JPEG %ux%u", (unsigned)jd->width, (unsigned)jd->height);
            }
        }
    }
    if (rc != JDR_OK) {
        ESP_LOGW(TAG, "JPEG error %d (baseline JPEG only)", (int)rc);
    }
    free(pool);
    free(jd);
    return rc == JDR_OK;
}

// At boot: the wallpaper from the microSD (picked in Galleria, else /sdcard/sfondo.jpg). Without
// a card or a readable file the face is plain dark (compose()).
static void decode_wallpaper(void)
{
    s_wall = heap_caps_malloc(SCR_W * SCR_H * 2, MALLOC_CAP_SPIRAM);
    if (!s_wall) {
        ESP_LOGW(TAG, "wallpaper: no memory");
        return;
    }
    bool ok = false;
    uint8_t *card;
    size_t n;
    if (media_wallpaper_load(&card, &n)) {
        ok = face_decode_jpeg(card, n, s_wall);
        heap_caps_free(card);
    }
    if (!ok) {
        heap_caps_free(s_wall);
        s_wall = NULL;
    }
}

// From the media task, LVGL lock held: px becomes the wallpaper (the face frees the old one).
void face_set_wallpaper(uint16_t *px)
{
    uint16_t *old = s_wall;
    s_wall = px;
    heap_caps_free(old);
    if (s_scr) {
        face_refresh();
        lv_obj_invalidate(s_scr);
    }
}

lv_obj_t *face_build(void)
{
    // TJpgDec is called directly (decode_wallpaper). LVGL's own JPEG image decoder, enabled by
    // CONFIG_LV_USE_TJPGD, would probe every image with a 4 KB buffer on the LVGL task's stack
    // (lv_tjpgd.c, decoder_info) and overflow it: unregister it.
    lv_tjpgd_deinit();

    s_scr = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(s_scr, lv_color_hex(DARK), 0);
    lv_obj_set_style_bg_opa(s_scr, LV_OPA_COVER, 0);
    lv_obj_remove_flag(s_scr, LV_OBJ_FLAG_SCROLLABLE);

    decode_wallpaper();
    s_px = heap_caps_malloc(SCR_W * SCR_H * 2, MALLOC_CAP_SPIRAM);
    if (s_px) {
        s_dsc = (lv_image_dsc_t){.header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_RGB565,
                                            .w = SCR_W, .h = SCR_H, .stride = SCR_W * 2},
                                 .data_size = SCR_W * SCR_H * 2, .data = (const uint8_t *)s_px};
        s_img = lv_image_create(s_scr);
        lv_image_set_src(s_img, &s_dsc);
        lv_obj_set_pos(s_img, 0, 0);
        lv_obj_remove_flag(s_img, LV_OBJ_FLAG_CLICKABLE);
    }
    s_wx_info = lv_label_create(s_scr);
    lv_label_set_text(s_wx_info, "");
    lv_obj_set_style_text_font(s_wx_info, &pet_font_s, 0);
    lv_obj_set_style_text_color(s_wx_info, lv_color_hex(0xc5dbe6), 0);
    lv_obj_set_style_text_align(s_wx_info, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_width(s_wx_info, WX_W - 20);
    lv_obj_align(s_wx_info, LV_ALIGN_TOP_MID, 0, WX_Y + WX_H - 52);

    s_batt_lbl = lv_label_create(s_scr);
    lv_label_set_text(s_batt_lbl, "");
    lv_obj_set_style_text_font(s_batt_lbl, &pet_font_s, 0);
    lv_obj_set_pos(s_batt_lbl, SCR_W / 2 + 6, BATT_Y + 5);

    lv_timer_create(tick_cb, 1000, NULL);
    return s_scr;
}

// Redraw now (the screen has just been shown or turned on).
void face_refresh(void)
{
    s_shown_min = -1;
    s_shown_wx = 0xffffffffu;
    s_shown_batt = -1000;
    update();   // also before the screen is loaded (show_face)
}
