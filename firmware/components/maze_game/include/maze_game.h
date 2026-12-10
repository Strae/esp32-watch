// Labirinto (Maze), from ESP32Watch-Maze by Alex Navarro (Sethyrus), commit 428433f:
// https://github.com/Sethyrus/ESP32Watch-Maze. MIT licence, (c) 2026 Alex Navarro (LICENSE in this
// folder). Modified by esp32-watch: see README.md in this folder.
#pragma once

#include <stdbool.h>

#include "esp_err.h"
#include "lvgl.h"

// Standalone (upstream ESP32Watch-Maze): takes the active screen and polls BOOT/PWR itself.
esp_err_t maze_game_start(void);

// Hosted mode (esp32-watch fork): the watch shell owns the screen and the buttons and
// forwards them here. All calls from the LVGL task or with the LVGL lock held.
// open: the first call initialises and calibrates the IMU (keep the watch still,
// ~0.7 s) and shows the mode menu on `screen`; later calls resume where it was.
// exit_cb is called by the "Salir" button of the mode menu.
esp_err_t maze_game_open(lv_obj_t *screen, void (*exit_cb)(void));
void maze_game_close(void); // leaving the app: a running game is paused
bool maze_game_back(void);  // PWR; false at the mode menu (the shell goes back to its menu)
void maze_game_boot(void);  // BOOT
bool maze_game_busy(void);  // a game is running: keep the screen on (tilt, no touch)
