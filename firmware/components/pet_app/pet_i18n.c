// UI translations from the microSD (fork esp32-watch). See pet_i18n.h. Portable C (stdio and
// LVGL only): the same file runs in tools/uisim. Loaded once at boot, before the UI is built;
// T() is then a hash lookup (no allocation, no I/O), cheap enough for every label.
#include "pet_i18n.h"

#include <dirent.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "esp_heap_caps.h"
#include "fonts/pet_fonts.h"
#include "lvgl.h"

#define FILE_MAX (256 * 1024)
#define FONT_MAX (2 * 1024 * 1024)

typedef struct {
    const char *key, *val;
} entry_t;

static char *s_blob;          // the file, unescaped in place (PSRAM)
static entry_t *s_tab;        // open addressing, s_cap a power of two
static size_t s_cap;
static char s_code[12];
static lv_font_t *s_fonts[3]; // the language's extra glyphs (fallbacks of pet_font_s/m/l)
static void *s_font_buf[3];

static uint32_t hash(const char *s)
{
    uint32_t h = 2166136261u;   // FNV-1a
    while (*s) {
        h = (h ^ (uint8_t)*s++) * 16777619u;
    }
    return h;
}

const char *T(const char *key)
{
    if (!s_tab || !key) {
        return key;
    }
    for (size_t i = hash(key) & (s_cap - 1);; i = (i + 1) & (s_cap - 1)) {
        if (!s_tab[i].key) {
            return key;
        }
        if (!strcmp(s_tab[i].key, key)) {
            return s_tab[i].val;
        }
    }
}

const char *i18n_current(void) { return s_code; }

// ---------- a small JSON reader (objects of strings, read in place) ----------

static const char *ws(const char *p)
{
    while (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t') {
        p++;
    }
    return p;
}

static int hexv(char c)
{
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

// p at the opening quote. Unescapes into the same buffer (the result is never longer) and
// returns the text, *next after the closing quote; NULL on a malformed string.
static char *jstr(char *p, char **next)
{
    if (*p != '"') {
        return NULL;
    }
    char *out = ++p, *start = p;
    while (*p && *p != '"') {
        if (*p != '\\') {
            *out++ = *p++;
            continue;
        }
        p++;
        switch (*p) {
        case 'n': *out++ = '\n'; p++; break;
        case 't': *out++ = '\t'; p++; break;
        case '"': case '\\': case '/': *out++ = *p++; break;
        case 'u': {
            unsigned cp = 0;
            for (int k = 1; k <= 4; k++) {
                const int v = hexv(p[k]);
                if (v < 0) {
                    return NULL;
                }
                cp = cp << 4 | (unsigned)v;
            }
            p += 5;
            if (cp < 0x80) {   // \uXXXX takes 6 bytes, its UTF-8 at most 3: it fits in place
                *out++ = (char)cp;
            } else if (cp < 0x800) {
                *out++ = (char)(0xC0 | cp >> 6);
                *out++ = (char)(0x80 | (cp & 0x3F));
            } else {
                *out++ = (char)(0xE0 | cp >> 12);
                *out++ = (char)(0x80 | (cp >> 6 & 0x3F));
                *out++ = (char)(0x80 | (cp & 0x3F));
            }
            break;
        }
        default: return NULL;
        }
    }
    if (*p != '"') {
        return NULL;
    }
    *out = 0;
    *next = p + 1;
    return start;
}

// Skips any JSON value (only to ignore fields this reader does not use).
static char *skip(char *p)
{
    p = (char *)ws(p);
    if (*p == '"') {
        char *n;
        return jstr(p, &n) ? n : NULL;
    }
    int depth = 0;
    for (; *p; p++) {
        if (*p == '"') {
            char *n;
            if (!jstr(p, &n)) {
                return NULL;
            }
            p = n - 1;
        } else if (*p == '{' || *p == '[') {
            depth++;
        } else if (*p == '}' || *p == ']') {
            if (--depth <= 0) {
                return depth < 0 ? p : p + 1;
            }
        } else if (depth == 0 && (*p == ',' || *p == '}')) {
            return p;
        }
    }
    return NULL;
}

typedef void (*field_fn)(const char *key, char *val_pos, char **next, void *ctx);

// Calls fn for each "key": value of the object at p; fn sets *next after the value (or leaves
// it NULL to skip the value). Returns the position after the closing brace, NULL if malformed.
static char *object(char *p, field_fn fn, void *ctx)
{
    p = (char *)ws(p);
    if (*p != '{') {
        return NULL;
    }
    p = (char *)ws(p + 1);
    if (*p == '}') {
        return p + 1;
    }
    for (;;) {
        char *n;
        const char *key = jstr(p, &n);
        if (!key) {
            return NULL;
        }
        p = (char *)ws(n);
        if (*p != ':') {
            return NULL;
        }
        p = (char *)ws(p + 1);
        char *after = NULL;
        fn(key, p, &after, ctx);
        p = after ? after : skip(p);
        if (!p) {
            return NULL;
        }
        p = (char *)ws(p);
        if (*p == ',') {
            p = (char *)ws(p + 1);
        } else if (*p == '}') {
            return p + 1;
        } else {
            return NULL;
        }
    }
}

// ---------- printf safety ----------

// The conversion letters of a format, in order ("%d of %s" -> "ds"); "%%" is not one.
static void convs(const char *s, char *out, size_t n)
{
    size_t k = 0;
    for (; *s; s++) {
        if (*s != '%') {
            continue;
        }
        s++;
        if (*s == '%') {
            continue;
        }
        while (*s && strchr("-+ #0123456789.*lhzjt", *s)) {
            if (*s == '*' && k + 1 < n) {
                out[k++] = '*';
            }
            s++;
        }
        if (!*s) {
            break;
        }
        if (k + 1 < n) {
            out[k++] = *s;
        }
    }
    out[k] = 0;
}

static bool same_convs(const char *a, const char *b)
{
    char x[16], y[16];
    convs(a, x, sizeof(x));
    convs(b, y, sizeof(y));
    return !strcmp(x, y);
}

// ---------- loading ----------

static char *read_all(const char *path, size_t max)
{
    struct stat st;
    if (stat(path, &st) != 0 || st.st_size <= 0 || (size_t)st.st_size > max) {
        return NULL;
    }
    char *buf = heap_caps_malloc((size_t)st.st_size + 1, MALLOC_CAP_SPIRAM);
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
    buf[n] = 0;
    return buf;
}

typedef struct {
    size_t count, ignored;
    bool fill;   // second pass: insert
    char font[16];
    char name[32];
    char def[12];
} ctx_t;

static void on_string(const char *key, char *pos, char **next, void *arg)
{
    ctx_t *c = arg;
    char *val = jstr(pos, next);
    if (!val) {
        *next = NULL;
        return;
    }
    if (!val[0] || !same_convs(key, val)) {
        c->ignored += !c->fill;
        return;
    }
    if (!c->fill) {
        c->count++;
        return;
    }
    for (size_t i = hash(key) & (s_cap - 1);; i = (i + 1) & (s_cap - 1)) {
        if (!s_tab[i].key || !strcmp(s_tab[i].key, key)) {
            s_tab[i] = (entry_t){key, val};
            return;
        }
    }
}

static void on_top(const char *key, char *pos, char **next, void *arg)
{
    ctx_t *c = arg;
    if (!strcmp(key, "strings")) {
        if (!c->fill) {
            *next = object(pos, on_string, c);   // first pass: count and unescape in place
        } else {
            *next = NULL;   // second pass works on the unescaped copy (see i18n_load)
        }
        return;
    }
    char *v = (*pos == '"') ? jstr(pos, next) : NULL;
    if (!v) {
        return;
    }
    if (!strcmp(key, "font")) {
        snprintf(c->font, sizeof(c->font), "%s", v);
    } else if (!strcmp(key, "name")) {
        snprintf(c->name, sizeof(c->name), "%s", v);
    } else if (!strcmp(key, "default")) {
        snprintf(c->def, sizeof(c->def), "%s", v);
    }
}

static bool safe_code(const char *code)
{
    const size_t n = strlen(code);
    if (!n || n >= sizeof(s_code)) {
        return false;
    }
    for (const char *p = code; *p; p++) {
        if (!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9') || *p == '-' ||
              *p == '_')) {
            return false;
        }
    }
    return true;
}

static void load_fonts(const char *dir, const char *font)
{
#if LV_USE_FS_MEMFS
    static const char *const SUFFIX[3] = {"s", "m", "l"};
    lv_font_t *const base[3] = {&pet_font_s, &pet_font_m, &pet_font_l};
    for (int i = 0; i < 3; i++) {
        char path[96];
        snprintf(path, sizeof(path), "%s/%s_%s.bin", dir, font, SUFFIX[i]);
        struct stat st;
        if (stat(path, &st) != 0) {
            continue;
        }
        s_font_buf[i] = read_all(path, FONT_MAX);
        if (s_font_buf[i]) {
            s_fonts[i] = lv_binfont_create_from_buffer(s_font_buf[i], (uint32_t)st.st_size);
        }
        if (s_fonts[i]) {
            base[i]->fallback = s_fonts[i];   // Cantarell first, these glyphs for the rest
        }
    }
    pet_font_clock.fallback = s_fonts[2];
#else
    (void)dir;
    (void)font;
#endif
}

bool i18n_load(const char *dir, const char *code)
{
    char path[96];
    ctx_t c = {0};
    if (!code || !code[0]) {   // the default of config.json
        snprintf(path, sizeof(path), "%s/config.json", dir);
        char *cfg = read_all(path, 4096);
        if (cfg) {
            object(cfg, on_top, &c);
            heap_caps_free(cfg);
        }
        code = c.def;
    }
    char want[sizeof(s_code)];   // code may point into c, cleared below
    if (!safe_code(code)) {
        return false;
    }
    snprintf(want, sizeof(want), "%s", code);
    code = want;
    snprintf(path, sizeof(path), "%s/%s.json", dir, code);
    char *raw = read_all(path, FILE_MAX);
    if (!raw) {
        return false;
    }
    // Pass 1 unescapes in place while counting, so pass 2 must not unescape again: it runs on
    // a fresh copy. Simpler than tracking positions, and the files are small (~20 KB).
    char *copy = heap_caps_malloc(strlen(raw) + 1, MALLOC_CAP_SPIRAM);
    if (!copy) {
        heap_caps_free(raw);
        return false;
    }
    strcpy(copy, raw);
    memset(&c, 0, sizeof(c));
    if (!object(raw, on_top, &c) || !c.count) {
        heap_caps_free(raw);
        heap_caps_free(copy);
        return false;
    }
    heap_caps_free(raw);
    size_t cap = 64;
    while (cap < c.count * 2) {
        cap <<= 1;
    }
    s_tab = heap_caps_calloc(cap, sizeof(entry_t), MALLOC_CAP_SPIRAM);
    if (!s_tab) {
        heap_caps_free(copy);
        return false;
    }
    s_cap = cap;
    s_blob = copy;
    ctx_t f = {.fill = true};
    // pass 2: find "strings" again and insert (the other fields were read in pass 1)
    char *p = strstr(s_blob, "\"strings\"");
    p = p ? strchr(p + 9, '{') : NULL;
    if (!p || !object(p, on_string, &f)) {
        heap_caps_free(s_tab);
        heap_caps_free(s_blob);
        s_tab = NULL;
        s_blob = NULL;
        return false;
    }
    snprintf(s_code, sizeof(s_code), "%s", code);
    if (c.font[0] && safe_code(c.font)) {
        load_fonts(dir, c.font);
    }
    LV_LOG_USER("i18n: %s, %u texts (%u ignored: empty or wrong %%-conversions)", code, (unsigned)c.count,
                (unsigned)c.ignored);
    return true;
}

static int lang_cmp(const void *a, const void *b) { return strcmp(((const i18n_lang_t *)a)->name, ((const i18n_lang_t *)b)->name); }

int i18n_list(const char *dir, i18n_lang_t *out, int max)
{
    DIR *d = opendir(dir);
    if (!d) {
        return 0;
    }
    int n = 0;
    struct dirent *e;
    while (n < max && (e = readdir(d)) != NULL) {
        const size_t len = strlen(e->d_name);
        if (len < 6 || len - 5 >= sizeof(out[n].code) || strcmp(e->d_name + len - 5, ".json") ||
            !strcmp(e->d_name, "config.json")) {
            continue;
        }
        memcpy(out[n].code, e->d_name, len - 5);
        out[n].code[len - 5] = 0;
        if (!safe_code(out[n].code)) {
            continue;
        }
        // the name is in the first 512 bytes: no need to read the whole file
        char path[320], head[513];
        snprintf(path, sizeof(path), "%s/%s", dir, e->d_name);
        FILE *f = fopen(path, "rb");
        size_t k = f ? fread(head, 1, sizeof(head) - 1, f) : 0;
        if (f) {
            fclose(f);
        }
        head[k] = 0;
        char *p = strstr(head, "\"name\"");
        p = p ? strchr(p + 6, '"') : NULL;
        char *nx;
        char *name = p ? jstr(p, &nx) : NULL;
        snprintf(out[n].name, sizeof(out[n].name), "%s", name ? name : out[n].code);
        n++;
    }
    closedir(d);
    qsort(out, (size_t)n, sizeof(out[0]), lang_cmp);
    return n;
}
