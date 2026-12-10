#pragma once

// UI translations (fork esp32-watch). Gettext style: every UI text in the code is written in its
// source language (Spanish for the pet and the maze, Italian for the rest) and wrapped in T();
// the text itself is the key. A language file on the microSD maps each key to its translation:
//
//   /sdcard/lang/<code>.json   {"name": "English", "font": "", "strings": {"Comer": "Eat", ...}}
//   /sdcard/lang/config.json   {"default": "it"}            (optional)
//   /sdcard/lang/<font>_s.bin, _m.bin, _l.bin               (optional: LVGL binary fonts for glyphs
//                                                            Cantarell lacks, e.g. "font": "ja")
//
// A missing file, key or card shows the source text. A translation whose printf conversions
// (%d, %s, ...) differ from the key's is ignored, so a broken file can never crash the UI.
// The language picked on the watch (NVS) wins over config.json. tools/i18n/check.py lists the
// keys (T("...") and N_("...") in the sources) and checks every language file.
#include <stdbool.h>
#include <stddef.h>

#define N_(s) s   // marks a text for tools/i18n without translating it here (arrays, engine code)

#define I18N_MAX_LANGS 12
typedef struct {
    char code[12];   // file name without .json
    char name[32];   // "name" in the file
} i18n_lang_t;

const char *T(const char *key);   // the translation, or key itself

// Boot (before the UI is built): loads <dir>/<code>.json; code NULL or "" = config.json's
// default. Returns false (and keeps the source texts) when there is nothing to load.
bool i18n_load(const char *dir, const char *code);
const char *i18n_current(void);   // the code loaded ("" = source texts)
int i18n_list(const char *dir, i18n_lang_t *out, int max);   // the languages on the card, by name
