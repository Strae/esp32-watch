# maze_game

The Labirinto (Maze) app, from [ESP32Watch-Maze](https://github.com/Sethyrus/ESP32Watch-Maze) by Alex Navarro (Sethyrus), copied at commit `428433f`. MIT licence, © 2026 Alex Navarro: see [LICENSE](LICENSE). The original design document is in [docs/maze](../../docs/maze/MAZE_DESIGN.md).

Changes made by esp32-watch (details in [FORK.md](../../FORK.md)):

- Hosted mode (`maze_game_open()` and related functions): the watch shell gives the app the screen and the buttons, and "Salir" returns to Apps. The standalone `maze_game_start()` is unchanged.
- Cantarell fonts (`pet_font_s`, `pet_font_l`) instead of Montserrat, and UI texts translated through `pet_i18n`.
- Adventure mode draws floor and walls as one image (`adventure_paint()`) instead of 384 LVGL objects.
- Game state in PSRAM; screen kept on during a game, game paused when leaving the app.
