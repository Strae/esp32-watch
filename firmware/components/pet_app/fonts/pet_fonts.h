#pragma once

// The only font of the firmware (fork esp32-watch, 2026-12-05): Cantarell, SIL OFL 1.1 (OFL.txt),
// from @fontsource/cantarell (the same font as Paty's Image-o-Matic), 4 bpp (anti-aliased):
//   pet_font_s/m  Cantarell Regular 17/20 px, pet_font_l Cantarell Bold 26 px: ASCII, Latin-1
//                 (accents, ° · × ¡ ¿) and …, plus the LVGL symbols the UI and the keyboard use (OK,
//                 CLOSE, PLAY, CHARGE, KEYBOARD, BACKSPACE, LEFT, RIGHT, NEW_LINE) from LVGL's
//                 Font Awesome 5 Free (scripts/built_in_font).
//   pet_font_clock Cantarell Bold 60 px, digits, ':' and '-' only.
// Generated with lv_font_conv 1.5.3; the exact command is at the top of each file. A new
// LV_SYMBOL_* in the UI must be added to the -r list of the Font Awesome part. The maze
// (components/maze_game) and the Meteo keyboard use these too: no Montserrat in the build.

#include "lvgl.h"

// Not const (fork): pet_i18n.c sets .fallback to a language's extra glyphs (e.g. Japanese from
// the microSD). After regenerating a file, drop the `const` of its lv_font_t again.
extern lv_font_t pet_font_s;
extern lv_font_t pet_font_m;
extern lv_font_t pet_font_l;
extern lv_font_t pet_font_clock;
