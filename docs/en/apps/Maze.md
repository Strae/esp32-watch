# Maze (Labirinto)

Tilt the watch to roll a ball to the hole. The game lives in the watch's Apps menu, next to the [Tamagochi](Tamagochi.md). [Project overview](../../../Project.md) · [Components and pinout](../../../hardware/Components.md)

> **Original project.** [ESP32Watch-Maze](https://github.com/Sethyrus/ESP32Watch-Maze) by **Alex Navarro** (Sethyrus), MIT licence, © 2026 Alex Navarro, copied at commit `428433f`. The original licence and design document are in [firmware/docs/maze/](../../../firmware/docs/maze/) (design document in Spanish, with an English translation). Maze generation, physics, modes and menus come from the original project; this repository adds the changes listed below. See also [CREDITS.md](../../../CREDITS.md).

## Game

- Every game generates a maze with a single solution, shaped to the screen's rounded corners.
- **Normal mode**: the whole maze fits on screen; Easy, Normal or Hard.
- **Adventure mode**: the maze is larger than the screen, with a camera that follows the ball and an optional hint towards the hole.
- **Motion sensor**: the ball moves with the QMI8658 accelerometer through `imu_service` of ESP32Watch-core. The sensor is calibrated with the watch held still; *Calibrate* in the menu repeats it.

## Integration in the firmware

| Item | Status on 2026-12-05 |
| --- | --- |
| Source | Upstream commit `428433f` (MIT), copied into `firmware/components/maze_game`. |
| Start | Opens from the *Labirinto* icon in the Apps menu. On first open it calibrates the sensor (about 0.7 s, watch still). |
| Buttons | Forwarded by the Apps menu. During a game PWR pauses. In the pause BOOT confirms: back to the game or, after *Exit*, leaving. From the game menu PWR or *Exit* return to Apps. |
| Screen | Does not turn off for inactivity during a game, since it is played without touching. Leaving the app or turning the screen off pauses the game. |
| Memory | The game state (about 40 KB) is in PSRAM, to leave internal RAM to Wi‑Fi. Uses Cantarell, the firmware's single font, instead of upstream's Montserrat. |
| Adventure drawing | **Changed by the fork.** Upstream moved up to 384 LVGL objects (floor and walls) every 20 ms step, so each frame cost 75 ms, about 9 per second. Floor and walls are now one RGB565 image in PSRAM (410×502, 400 KB), painted in C only when the view moves by at least one pixel. Hole, ball and compass stay LVGL objects. Without enough PSRAM it falls back to upstream's method. Map generation was never the problem: it takes a few milliseconds. |
| Texts | Written in Spanish as upstream, translated with the language files on the microSD (Italian, English, German, Japanese). |

## To check on the board

1. Calibration on first open, then ball movement in both modes and at every difficulty.
2. Pause with PWR, resume with BOOT and exit with confirmation. Victory, *Play again* and back to the menu.
3. Leaving to Apps during a game and resuming paused. Screen off during a game.
4. Consumption: `imu_service` cannot be turned off, so after the first game the sensor stays on. Measure the battery impact and consider a stop function in ESP32Watch-core.

## Ideas

- Best times per difficulty saved in NVS.
- Mazes from the microSD, together with the Tamagochi minigame packs.
