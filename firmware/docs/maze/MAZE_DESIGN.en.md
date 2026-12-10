> **English translation** of [MAZE_DESIGN.md](MAZE_DESIGN.md), from the original ESP32Watch-Maze project by Alex Navarro (Sethyrus), MIT licence, © 2026 Alex Navarro ([LICENSE](LICENSE), <https://github.com/Sethyrus/ESP32Watch-Maze>). It describes upstream at commit `428433f`; this fork's changes are in [Maze.md](../../../docs/en/apps/Maze.md) and [FORK.md](../../FORK.md).

# Maze Game Design

Design document of ESP32Watch-Maze. It defines the maze game with an IMU-controlled ball, the initial normal mode and the decisions that should allow adding larger modes without rewriting the core.

## Goal

Build a physical maze game:

- Starting a game generates a new maze.
- The ball starts near a logical corner.
- The hole appears in the opposite corner.
- The corner pair is chosen at random each game, always opposite.
- The maze has a single solution and many wrong paths.
- The ball moves by tilting the watch with the QMI8658.
- On winning a `Victoria` (victory) screen appears with `Jugar de nuevo` (play again) and `Menu` buttons.

The first mode implemented will be `Normal`. The menu must be ready to list several modes even if only this one exists at first.

## Hardware and stack

- Board: Waveshare `ESP32-S3-Touch-AMOLED-2.06`.
- Display: AMOLED `410 x 502`, QSPI, Waveshare BSP.
- IMU: `QMI8658` over I2C, using `bsp_i2c_get_handle()` after starting the BSP.
- Framework: `ESP-IDF 5.5.4 + LVGL 9 + waveshare/esp32_s3_touch_amoled_2_06`.
- Do not use ESP-Brookesia in this project unless the direction explicitly changes.

Critical rules:

- Keep `main/main.c` as a small bootstrap.
- Encapsulate game and IMU in separate components or modules.
- Every `lv_*` call outside the LVGL context must be protected with `bsp_display_lock()` and `bsp_display_unlock()`.
- Do not create a second I2C bus; reuse the BSP handle.

## Closed decisions

| Area | Decision |
| --- | --- |
| Initial mode | `Normal` |
| Difficulties | `Facil` (easy), `Normal`, `Dificil` (hard) |
| Start/goal | Random opposite corners |
| IMU calibration | Once at app start, reused across games |
| Manual recalibration | Small button on the initial screen |
| Victory | Overlay/screen with `Jugar de nuevo` and `Menu` |
| Normal maze | Fits entirely on screen |
| Future large maze | World larger than the screen with a camera centred on the ball |
| Solution | Perfect maze, no loops in normal mode |

## Screen flow

```text
App start
  -> Initialise display/BSP
  -> Initialise IMU
  -> Calibrate IMU once
  -> Initial screen
       - Normal mode
       - Calibrate
  -> Normal mode
       - Easy
       - Normal
       - Hard
  -> Game
       - generate maze
       - start physics
  -> Victory
       - Play again
       - Menu
```

UX notes:

- The `Calibrar` (calibrate) button must be accessible but secondary.
- During calibration show brief feedback: `Calibrando... manten quieto` (calibrating... hold still).
- If the IMU fails, show a clear notice and allow going back to the menu.
- On the victory screen, `Jugar de nuevo` reuses the same mode and difficulty; `Menu` goes back to selection.

## Screen geometry

The screen is not a fully visible rectangle: it has rounded corners. The maze must not generate paths, ball or hole in areas that could be hidden.

Official Waveshare dimension source:

- Approximate visible area: `33.09 mm x 40.51 mm`.
- Corner radius: `R9.2 mm`.
- BSP resolution: `410 x 502`.

Recommended conversion:

```text
px_per_mm_x = 410 / 33.09 = 12.39 px/mm
px_per_mm_y = 502 / 40.51 = 12.39 px/mm
corner_radius_px = 9.2 * min(px_per_mm_x, px_per_mm_y) = 114 px approx.
```

The official `04_Immersive_block` example uses `SCREEN_WIDTH_MM=33.09`, `SCREEN_HEIGHT_MM=41.51`, `CORNER_RADIUS_MM=9.2`. The `41.51` height does not match the `410x502` ratio; the official image shows `40.51`, which does. For this game use `40.51` unless a physical measurement says otherwise.

Rounded rectangle model:

```text
screen_w = 410
screen_h = 502
corner_r = 114
safe_margin = ball_radius + wall_thickness + visual_margin
```

A ball centre position `(x, y)` is playable if it lies inside the rounded rectangle shrunk by `safe_margin`.

Conceptual function:

```text
inside_rounded_rect(x, y, w, h, r, margin):
  x = clamp test point against [r, w-r]
  y = clamp test point against [r, h-r]
  if point is outside a corner square:
    require distance to corner center <= r - margin
  otherwise valid
```

For maze cells, a cell is valid only if the ball fits inside that cell and its main crossing points do not invade the cut-out. At first use a conservative test:

- Test the cell centre.
- Test four interior points offset by `ball_radius + wall_thickness`.
- Invalidate the cell if any of those points falls outside the safe area.

This reduces the risk of a corridor looking valid while the ball or hole is partly invisible.

## Difficulty

The initial difficulty is controlled mainly by the number of cells. The board adapts to the screen size and derives from the matrix.

| Difficulty | Columns | Rows | Intent |
| --- | ---: | ---: | --- |
| Easy | 9 | 11 | Wide cells, large ball, clear reading |
| Normal | 12 | 15 | Balance between precision and exploration |
| Hard | 15 | 18 | Narrow corridors and more precision |

Derived values:

```text
cell_w = viewport_w / cols
cell_h = viewport_h / rows
cell_size = min(cell_w, cell_h)
wall_thickness = clamp(round(cell_size * 0.08), 2, 5)
ball_radius = cell_size * ball_radius_factor
hole_radius = ball_radius * hole_radius_factor
```

Initial factors:

| Difficulty | `ball_radius_factor` | `branch_select_percent` | `min_solution_ratio` |
| --- | ---: | ---: | ---: |
| Easy | `0.30` | `25` | `1.10` |
| Normal | `0.28` | `40` | `1.00` |
| Hard | `0.25` | `55` | `1.00` |

`min_solution_ratio` is multiplied by `rows + cols` to get the minimum length of the path from start to goal (in cells).

`branch_select_percent` controls the Growing Tree algorithm. High values pick more random cells from the active frontier and tend to generate more branches; low values behave more like DFS and produce longer corridors.

## Data model

The core must not depend on LVGL. It must work in world coordinates and with a cell matrix.

```c
typedef enum {
    MAZE_DIR_TOP = 0,
    MAZE_DIR_RIGHT,
    MAZE_DIR_BOTTOM,
    MAZE_DIR_LEFT,
} maze_dir_t;

typedef struct {
    uint8_t walls;       // bits TOP/RIGHT/BOTTOM/LEFT
    bool valid;          // inside the safe visible area
    bool visited;        // only during generation
} maze_cell_t;

typedef struct {
    int cols;
    int rows;
    maze_cell_t *cells;
    int start_col;
    int start_row;
    int goal_col;
    int goal_row;
} maze_board_t;
```

Recommended access:

```text
cell(board, row, col) = cells[row * cols + col]
```

Do not use huge arrays on the stack. For normal mode the board is small, but the future large mode may grow. Allocate the matrix in heap/PSRAM or as a buffer owned by the component.

## Maze generation

Use a perfect maze over valid cells. A perfect maze is a tree: there is exactly one path between any pair of connected cells. This satisfies `single valid path to the exit` and generates false branches without designing paths by hand.

Recommended algorithm: Growing Tree with configurable selection.

Steps:

1. Compute screen geometry, cells, ball, wall and safe mask.
2. Initialise all cells with four walls.
3. Mark `valid=false` on cells that invade the rounded corners.
4. Choose a random corner as logical origin.
5. Choose the opposite corner as logical destination.
6. Find the valid cell nearest the logical origin.
7. Find the valid cell nearest the logical destination.
8. Run Growing Tree from start over valid cells only.
9. Check that goal is reachable and the board meets the minimums.
10. Regenerate with another seed if not, up to an attempt limit.

Corner selection:

| Start | Goal |
| --- | --- |
| Top-left | Bottom-right |
| Top-right | Bottom-left |
| Bottom-left | Top-right |
| Bottom-right | Top-left |

Safe corner cell search:

- Iterate by Manhattan distance from the logical corner.
- Pick the first `valid` cell that allows placing ball/hole centred.
- Avoid cells invalid because of the screen radius.
- If several tie, pick one at random for variety.

Checks after generation:

| Check | Reason |
| --- | --- |
| `start` and `goal` valid | Avoids impossible games |
| `goal` reachable | The mask must not isolate the destination |
| solution path >= minimum | Avoids trivial mazes |
| dead ends >= minimum | Guarantees wrong paths |
| single valid component | Avoids islands from the mask |

If Growing Tree runs from `start` and all valid cells form one connected component, the result is already perfect. Validation is still useful for logs and safety.

Do not add extra walls after generation if they could break the single-solution property. Do not remove extra walls in normal mode, because that would create loops and several solutions.

## Physics and IMU

The QMI8658 returns acceleration in milli-g by default. Use the mapping validated for the screen:

```c
screen_x = -data.accelY / 1000.0f;
screen_y =  data.accelX / 1000.0f;
```

Recommended initialisation:

- Start the display with core's `watch_display_start()` (not `bsp_display_start()`, which registers the panel as RGB; see core GOTCHAS).
- Get I2C with `bsp_i2c_get_handle()`.
- Initialise the QMI8658 at `QMI8658_ADDRESS_HIGH`.
- Use a high ODR, for example `500Hz`, even if the app consumes snapshots at `50Hz`.
- Start with the `8G` range for consistency with bring-up; consider `2G` if it proves to improve precision without saturating.

Calibration:

- Calibrate once at app start.
- Take 100 to 200 samples with the watch still.
- Apply the same axis mapping before averaging.
- Store `bias_x` and `bias_y` in RAM.
- The menu's `Calibrar` button repeats the process.
- Persist in NVS only if it later proves useful; not in the first version.

Initial filter:

```text
smooth += alpha * (raw - smooth)
alpha = 0.20 to 0.35
deadzone = 0.015g to 0.05g
```

Read architecture:

- Preferred option: `imu_service` with a FreeRTOS task that publishes the last filtered vector.
- The task must not call LVGL.
- The game timer reads the last vector and updates physics/render in the LVGL context.
- If simplified by reading the IMU in an `lv_timer`, keep the read short and move it to a service if it causes jitter.

## Physics model

The ball is modelled as a circle in world coordinates.

State:

```c
typedef struct {
    float x;
    float y;
    float vx;
    float vy;
    float radius;
} maze_ball_t;
```

Rules:

- `(x, y)` is the ball's centre.
- The ball starts centred on `start`.
- The hole is centred on `goal`.
- IMU acceleration changes velocity.
- Friction is applied per `dt`.
- The maximum velocity avoids tunnelling and keeps control.

Initial constants:

```text
physics_hz = 50
base_dt = 0.020 s
accel_factor = 500 to 900 px/s^2 per g
friction = 0.90 to 0.94 per base frame
max_velocity = cell_size * 7 to 10 per second
bounce = 0.0 to 0.25
```

For a maze, little bounce is best. A high bounce makes the ball feel unstable and can get it stuck in corners. The first version should use cancellation or very low bounce.

## Collisions

Collisions must not depend on LVGL objects. LVGL only shows the result.

Goals:

- The ball does not pass through walls even with slow frames.
- The ball slides along walls when hitting diagonally.
- It does not get stuck in corners from contradictory corrections.
- Cells invalid because of the rounded corner are treated as solid.

Recommended algorithm:

1. Compute the real `dt` since the previous tick.
2. Split the movement into substeps if the expected displacement is large.
3. In each substep, resolve the X and Y axes separately.
4. When crossing a cell boundary, check the wall and the validity of the neighbouring cell.
5. If blocked, clamp to the exact limit minus/plus radius.
6. Reduce or invert the velocity on the blocked axis.

Substeps:

```text
max_step = max(2 px, ball_radius * 0.45)
steps = ceil(max(abs(dx), abs(dy)) / max_step)
steps = clamp(steps, 1, 5)
```

X axis resolution:

```text
target_x = x + dx
current row = floor(y / cell_h)
current col = floor(x / cell_w)

if moving right:
  while target_x + radius crosses right boundary:
    if right wall exists or neighbor invalid:
      target_x = boundary_x - radius
      vx = -vx * bounce
      break
    else col++

if moving left:
  while target_x - radius crosses left boundary:
    if left wall exists or neighbor invalid:
      target_x = boundary_x + radius
      vx = -vx * bounce
      break
    else col--
```

Resolve Y the same way with `top/bottom`. After X, recompute the column before resolving Y to allow natural sliding.

Special cases:

- If the ball ends up in an invalid cell because of a bug or corruption, put it back at the last valid position and set velocity to zero.
- If `dt > 100 ms`, clamp it to `20 ms` or pause a frame to avoid jumps after stalls.
- Avoid walls thinner than `2 px`.

## Victory and hole

The hole is shown as a circle at the centre of `goal`.

Initial parameters:

```text
hole_radius = ball_radius * 1.10
win_radius = ball_radius * 0.65
```

Victory condition:

```text
distance(ball_center, hole_center) <= win_radius
```

Optional, to tune the feel:

- Require the ball to be inside the `goal` cell.
- Require low velocity to simulate falling into the hole.
- Animate the ball by reducing scale/opacity before showing victory.

First version: immediate victory when the distance is met. Simple and easy to validate.

## LVGL rendering

### Normal mode

The board fits entirely on screen. Render the walls once per game and update only the ball each frame.

Objects:

- `root`: screen or main container.
- `board_layer`: background and walls.
- `hole`: circle at goal.
- `ball`: the ball's circle.
- `overlay`: victory or messages.

Wall rendering:

- Create LVGL rectangles for walls.
- Draw only the `top` and `left` walls per cell, plus the board's `bottom/right` border.
- Fill invalid cells as solid blocks or leave them out with a dark background; for debugging, filling them helps.
- Create objects when the game starts, not per frame.
- Do not change styles per frame.

Visual order:

```text
background
invalid/corner mask debug blocks
walls
hole
ball
overlay
```

Suggested initial style:

- Background: dark or sober wood.
- Walls: high contrast, `2..5 px`.
- Ball: bright colour with a light shadow.
- Hole: black with a subtle ring.

### Future large mode

The large mode must reuse `maze_board`, `maze_generator` and `maze_physics`. Only the viewport/camera changes.

Model:

- The world can be `50x50` or larger.
- The ball has a world position.
- The camera follows the ball and is clamped to the world limits.
- On screen the ball stays near the centre while the maze scrolls.
- The hole appears in a random corner of the world, without saying which.

Efficient rendering:

- Keep a pool of LVGL objects for visible walls.
- Redraw the pool only when the camera crosses into another cell.
- Between crossings, move a parent container with a sub-cell offset.
- Hide the hole if it is outside the viewport.

This pattern was already partly tested in the reference project and is better than recreating hundreds of objects per frame.

## Proposed architecture

Recommended initial structure (`imu_service` lives in the `watch_board` component of [ESP32Watch-core](https://github.com/Sethyrus/ESP32Watch-core), downloaded as a dependency):

```text
components/
|-- maze_game/
|   |-- include/maze_game.h
|   |-- maze_app.c
|   |-- maze_generator.c
|   |-- maze_physics.c
|   |-- maze_render_lvgl.c
|   |-- CMakeLists.txt
|   `-- idf_component.yml
main/
`-- main.c
```

Responsibilities:

| Module | Responsibility |
| --- | --- |
| `main.c` | Start BSP/display, brightness and app |
| `imu_service` (core) | QMI8658, calibration, filter, acceleration snapshot |
| `maze_generator` | Create the perfect board and validate it |
| `maze_physics` | Ball, integration, collisions, victory |
| `maze_render_lvgl` | LVGL objects and visual updates |
| `maze_app` | Screen state, menu, difficulty, timers |


## App state

```c
typedef enum {
    MAZE_APP_STATE_BOOT,
    MAZE_APP_STATE_CALIBRATING,
    MAZE_APP_STATE_MODE_MENU,
    MAZE_APP_STATE_DIFFICULTY_MENU,
    MAZE_APP_STATE_PLAYING,
    MAZE_APP_STATE_VICTORY,
    MAZE_APP_STATE_ERROR,
} maze_app_state_t;
```

Main transitions:

| From | Event | To |
| --- | --- | --- |
| `BOOT` | IMU ok | `CALIBRATING` |
| `CALIBRATING` | ok | `MODE_MENU` |
| `MODE_MENU` | Normal | `DIFFICULTY_MENU` |
| `MODE_MENU` | Calibrate | `CALIBRATING` |
| `DIFFICULTY_MENU` | difficulty | `PLAYING` |
| `PLAYING` | win | `VICTORY` |
| `VICTORY` | Play again | `PLAYING` |
| `VICTORY` | Menu | `MODE_MENU` |

## Performance

Initial budget:

| Area | Target |
| --- | --- |
| Physics | 50 Hz |
| Ball update | 50 Hz max |
| Wall redraw, normal | Only when generating a game |
| Wall redraw, large | Only when the camera changes cell |
| Logs | Never per frame |

Rules:

- Do not create or destroy LVGL objects in the physics loop.
- Do not use `lv_obj_clean()` per frame.
- Precompute cell geometry.
- Store walls as a bitmask.
- Use `esp_random()` for the seed and log seed/config to reproduce failures.
- Measure times with `esp_timer_get_time()` during development if there is jitter.

## Validation

Generation validation:

- Log difficulty, seed, rows, columns, start, goal.
- Count valid cells.
- BFS from start to confirm goal is reachable.
- Confirm all valid cells belong to the same component.
- Count the solution length.
- Count dead ends.
- Regenerate if the minimums are not met.

Collision validation:

- Tilt against each outer wall and check it does not pass through.
- Enter inner corners diagonally and check it slides or stops without getting stuck.
- Temporarily force a high `dt` and check it does not pass through walls.
- Test cells near the rounded corners.

IMU validation:

- Tilt right moves the ball right.
- Tilt left moves the ball left.
- Tilt up moves the ball up.
- Tilt down moves the ball down.
- Recalibrating from the menu reduces drift when the watch is still.

Visual validation:

- Start and goal always visible.
- The whole ball always visible.
- The whole hole always visible.
- No playable corridor is cut by the physical corners.
- The victory screen can be touched without physics still moving the ball.

Minimum check before closing an iteration:

```sh
source "$HOME/.espressif/v5.5.4/esp-idf/export.sh"
idf.py build
```

Final validation of controls, corners and performance requires real hardware.

## Risks and mitigations

| Risk | Mitigation |
| --- | --- |
| Ball passes through walls | Substeps, resolve X/Y separately, limit velocity |
| Ball gets stuck in corners | Low/zero bounce, exact clamp, keep last valid position |
| Paths in non-visible areas | Mask with `R9.2 mm` and margin for ball/wall |
| Trivial maze | Minimum length and dead ends, regeneration |
| Jitter from I2C/LVGL | Separate `imu_service`, no heavy I2C in render |
| Too many LVGL objects | Create once, top/left walls, pool in large mode |
| IMU drift | Initial calibration and manual button |

## Implementation phases

1. Create a minimal `imu_service` with init, calibration and filtered read.
2. Create `maze_generator` without LVGL and validate maze logs.
3. Create the menu screens and difficulty selection.
4. Render the static normal maze.
5. Add physics and collisions with the ball.
6. Add victory, replay and back to menu.
7. Tune constants on hardware.
8. Document results in this document or, if hardware-related, in ESP32Watch-core's `docs/BRINGUP.md`.

## Criteria for future extensions

The large mode must not fork the maze logic. It must reuse:

- `maze_board_t`.
- Perfect generation.
- Valid cell mask, adapted to viewport/camera.
- Physics and collisions in world coordinates.
- IMU/calibration.

Only these should change:

- World size configuration.
- Initial position at the centre or a nearby safe area.
- Hidden placement of the hole in a world corner.
- Rendering with camera and pool of visible walls.
- Search/exploration UX.
