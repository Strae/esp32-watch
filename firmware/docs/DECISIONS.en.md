> **English translation** of [DECISIONS.md](DECISIONS.md), from the original ESP32Watch-Pet project by Sethyrus (MIT, <https://github.com/Sethyrus/ESP32Watch-Pet>), plus the fork's F1–F3. It describes upstream as of 2026-10-18; this fork's changes are in [FORK.md](../FORK.md).

# Decisions

Record of the project's decisions. General criterion (user, 2026-10-17): **function comes first**; any path that could cause problems or work badly is dropped, even if it is flashier. Technical decisions were taken with verified data (core code and test builds; see `PET_TECH.md`).

## Product (user / brief)

| # | Decision | Detail |
| --- | --- | --- |
| D1 | ~~Forgiving tone~~ | ~~It never dies.~~ Replaced in the fork by F1 (`FORK.md`): health, critical state, death with grace after absence, and a new egg. |
| D2 | ~~Growth by environment~~ | ~~The signal diet is the main axis.~~ Replaced by R16: Wi‑Fi is optional exploration. |
| D3 | Mixed use | Desk and wrist modes, detected automatically. |
| D4 | 100% code-generated art | No third-party assets in the product. |
| D5 | Visible evolution | Changes shape between stages and by branch. |
| D6 | Deployment | App next to the others **and** standalone. Launcher/watch-face mode left for the future. |
| D7 | Art approach | Hand-made pixel-art masks in C + variation by seed + face and animation by code. |
| D8 | Life cycle | ≈ 1 week to adult. With v2 (R16): adult on day 4–5 playing daily, 8–11 with one visit a day. |
| D9 | MVP radios | Passive Wi‑Fi only; BLE after measuring. |

## Technical (closed on functional grounds)

| # | Decision | Why |
| --- | --- | --- |
| T1 | **One binary for app and standalone**, no Kconfig; the mode is detected with `watch_launcher_is_available()` | Verified in `watch_launcher.c`: it is false when the app runs from `factory`. A single path to test. |
| T2 | **Flash budget ≤ 1.5 MiB** | That is what fits in `factory` for standalone. Measured: 0.99 MiB with scan-only Wi‑Fi (~530 KB margin). |
| T3 | **No deep sleep in the MVP** (in neither mode) | In app mode it would boot the Launcher; in standalone it is neither measured nor supported by `watch_board`. Light sleep for everything. |
| T4 | **Scanning with the screen off via `watch_power_screen_off(timeout, stay_awake)`** | `watch_power_sleep()` turns the screen back on when woken by timeout (verified in `watch_power.h`). |
| T5 | **LVGL UI via `watch_display_start()`**; creature scene as an RGB565 image in PSRAM filled by `pet_render` | It is how core manages sleep, touch and brightness; the scene needs only 12.5 fps. Plan B (own framebuffer) without touching `pet_render`, only if test D1 fails. |
| T6 | **`buffer_lines = 20`** in `watch_display` | Frees ~49 KB of internal RAM for Wi‑Fi (the BLE case in `GOTCHAS.md`). |
| T7 | **48×48 creature canvas at ×6** (288×288 px) | Leaves ~70 px of HUD and ~120 px of tray; a single pixel size. |
| T8 | **Scan-only Wi‑Fi**: no `esp_netif`/lwip, no IRAM optimisations, buffers in PSRAM, `nvs_enable = 0`, init/deinit per scan, country `ES` | Measured: ≈ −180 KB of flash and ≈ −20 KB of internal RAM against the default config; does not touch the shared NVS. |
| T9 | **Slot `ota_5`** in app mode | Free; `ota_4` remains core's test slot. |
| T10 | **Power target: wrist scanning adds ≤ 25% over light sleep without radio** | The reference to set the frequency in F2. |
| T11 | **Frequencies**: provisional desk ~60 s, wrist 15 min; final after E0–E2 | Nothing is fixed without measuring. |
| T12 | **Wake only with buttons**; raising the wrist reacts only with the screen on | Core has not validated the IMU interrupt; consistent with the Launcher. |
| T13 | **A/B persistence with CRC in NVS `pet`**, payload that only grows, ≥ 30 s between writes + 10 min heartbeat | Resistant to power cuts and migratable. |
| T14 | **SipHash-2-4 hash with per-device key**, 32 bits | Privacy at no cost; collisions irrelevant with 64 entries. |
| T15 | **Contact sheets:** PNG with `stb_image_write` (vendored with its notice); GIF with `ffmpeg` (installed) from the PNGs, optional | No unusual dependencies; PNG only in CI. |
| T16 | **Interactive simulator with SDL2** (installed via Homebrew); headless tests do not depend on SDL | Tests run on any machine and in CI. |
| T17 | **Host tests in a separate workflow** (`host-tests.yml`) | `check_apps.sh` requires `build.yml` to be identical to the template's. |
| T18 | **Reference CC0 packs outside the repo** | No licences or attributions to maintain. |

## Product (closed by me, revisable)

| # | Decision |
| --- | --- |
| R1 | Navigation: tap = pet; swipe up = pantry; down = status; BOOT = accept; short PWR = back (at the root: Launcher in app mode, nothing in standalone). |
| R2 | Night by default 23:00–08:00, adjustable. |
| R3 | *(Replaced by R22.)* Minimal audio (new signal, pet, hunger) with waves generated in C, mutable and silent at night; the last item of F2, cut if it complicates power. |
| R5 | Age counted from installation (not from hatching); maximum deadlines at 7 days (juvenile) and 14 (adult). With one visit a day hatching took long and the 14-day deadline went to 16. |
| R6 | Domestic gives +1 PC. Without it, a stay-at-home pet did not grow (only +10/day from visits) and waited for the deadline. |
| R7 | Snacking and absence eat the **oldest** bite and count for the diet: the diet depends on the environment and the player biases it. Rejected alternative: always eat domestic (every player who goes out would end up Homebody even living outside). |
| R8 | Familiarity scores update in **epochs of ≥ 20 min**; so desk mode does not promote an AP to familiar in 5 min. |
| R9 | Linear passive decay of stats; damping only on per-event gains and losses. |
| R10 | Drawing tasks with an 8 KB stack (measured: `pet_render` uses ~5.5 KB) and `ESP_MAIN_TASK_STACK_SIZE=8192`. |
| R11 | First playable app (2026-10-17): no IMU (shake and greeting left out: `imu_service` cannot be turned off and would keep the sensor on during sleep). Desk mode = USB connected, without checking stillness (A3 still open). |
| R12 | On USB, `watch_power_screen_off` does not call `stay_awake`: `radio_task` also checks the scan schedule (every 5 s, only with the screen off); on battery `stay_awake` still drives it. Whoever finishes a scan with the screen off saves the game. |
| R14 | Hourly diary of battery and scans in NVS (`pet:tlm`, 120 entries of 10 B, one blob rewritten every hour), read with `tools/read_log.py`: measures power with the app itself, without test firmware. Each row carries USB, screen and boot; mV/h is only valid between consecutive rows on battery. |
| R15 | Eating and petting reset boredom (`last_novel_s`), not curiosity: with a stable environment the pet is no longer bored all day. Fixed notices under the time: pantry full, expiring soon (< 2 h), distant signal to eat. |
| R13 | Curiosity about a new signal (`MOOD_CURIOUS`) is drawn with a neutral face, not the surprised one (confusing: it looked like a fright). Surprise is kept for the shake. |

## Redesign v2 (2026-10-18)

Reason (user, 2026-10-18): game v1 was simple, unclear and boring; nothing the player did relieved boredom, everything depended on wearing the watch and testing each change took days.

| # | Decision | Why |
| --- | --- | --- |
| R16 | **Game v2** (`PET_DESIGN.md`). Four needs, each with a clear action: food → eat, fun → play, hygiene → clean (droppings), energy → sleep or nap. Also coins, a food menu, three minigames, wishes, level and XP, accessories, album and generations. **Wi‑Fi is no longer the food** and becomes optional exploration: new signals give coins, treats and milestones with gifts. | Every visit has something to do and a reward, and it can be played entirely at home. The bots check it: whoever plays at home evolves as fast as whoever goes out (B2). |
| R17 | **Tests without the watch:**<br>- player bots in `tests/`, simulating weeks in seconds;<br>- deterministic minigames with bots;<br>- `tools/uisim`: the real LVGL interface on the PC, with scripted screenshots;<br>- time speed ×10/×60 and "+1 h" in Settings.<br>Only short feel and smoothness tests remain on the watch. | Testing each change by wearing the watch for days was unworkable. |
| R18 | **Adult branch from the most-played game**: Catch → Jumper (the old Explorer's shape), Memory → Sage, Weights → Strongman; without play, Homebody. The variant comes from care. That makes 16 forms for the album and, with generations, it can be completed. | The player decides what it becomes by playing; before, the Wi‑Fi environment decided. |
| R19 | **v3 save with migration from v2:**<br>- mood → fun;<br>- PC × 5 → XP;<br>- pantry: domestic → bread, exotic and urban → treats;<br>- the Explorer branch becomes Jumper.<br>The watch's pet is kept (checked with its real save, `tests/fixtures/watch_v2_*.bin`, anonymised: fake key and no network tables). Prior NVS copy in `backups/` (outside git). | Not losing the user's existing baby. |
| R20 | **Screen off = absence.** The engine only advances with the screen on, so the absence rules set the day's pace: food at 60%, fun and hygiene at 50%, with floors. | Calibrated with the bots, which spend the day mostly with the screen off, like the watch. |
| R21 | **Time speed affects only the game clock.** It lives in RAM and returns to ×1 on restart. Saves, battery and diary follow the RTC, and at least 1 real minute passes between scans. | At ×60 time-based saves would multiply NVS writes. |

## Affection and look (2026-10-18, in progress)

Reason (user): the look feels "AI-made" and not pretty, there is no sound, particles always come out in the same place and the creature barely moves. Agreed order: first what does not depend on the look (typography, sound, particles and free bread); then mock-ups of 2 or 3 visual directions to choose from; then, with the chosen look, a living scene and reworked minigames.

| # | Decision | Why |
| --- | --- | --- |
| R22 | **Code-generated 8-bit sound** (`pet_sound`, replaces R3): square, triangle and noise, 4 voices, 16 kHz mono. Includes the **creature's voice**, which changes with species and seed and varies a little each time, action and game effects. Volume Off/Low/Medium/High in Settings (v4 save). Silent at night and while sleeping. The codec opens when sounding and closes after 1.5 s of silence, and before the screen turns off. | Gives personality almost for free. The speaker was already tested (Launcher, Doom), the amplifier is on only while sounding and the sounds are checked on the PC (`sim sounds`, `expect_sound` in uisim). |
| R23 | **Random particles** (`pet_parts_*` in `pet_scene`): random position, speed, gravity, sway, size and life in each burst. Bubbles that rise and pop, coins that spin and bounce, sparks, crumbs when eating, dust when stepping, Z when sleeping, stars on level-up and dizziness. | Fixed effects looked dull (user). |
| R24 | **Typography with accents and ñ** instead of Montserrat, which lacks them: first Barlow and, with R26, pixel Jersey 15/10. Interface texts now use correct spelling. | Without accents the interface looked unfinished. |
| R26 | **Look A, "pocket toy"** (chosen by the user among three mock-ups, `make -C tools/uisim mock`). The screen is the pixel-art room (`pet_render/pet_room`), with the window showing the time of day and the light off at night. HUD with pips, wooden tray, RPG menus and pixel font Jersey 15/10 at 1 bpp (replaces Barlow). | It conveys the most affection and the room makes space for activities. With the dark wall, power stays at a middle point. |
| R27 | **Reworked minigames:**<br>- Weights becomes precision (arrow and zone, 3 lives);<br>- Memory with dance and increasing rhythm;<br>- Catch with ×2 streak and a sunset sky;<br>- own backgrounds (meadow, stage, gym) and particles;<br>- difficulty by level (up to 10). | Weights was tapping nonstop: tiring and requiring no skill. Memory and Catch were flat. The bots check they stay playable (B10, also at level 10). |
| R28 | **Living scene:** activities on its own based on training (ball, weight, book or dozing) and a gaze that follows the finger. | Progress shows before evolving and the creature does not look still. |
| R25 | **Free bread without coins:** if there is not enough for the cheapest dish, bread costs nothing. | Avoids the "no coins and can't play" deadlock (tired, sick or at night). |

| R4 | Numeric values in `PET_DESIGN.md` as a starting point; calibrated with tests A1–A10 in F1. |

## Open

| # | Decision | When |
| --- | --- | --- |
| A1 | Species name (candidates: *Beacot*, *Sigmon*, *Aetherling*); the project remains `ESP32Watch-Pet` | on seeing the first creature (C1) |
| A2 | Passive time per channel. **Provisional: 150 ms** (R1: 120 ms detected the same as 360 ms, 3-4 APs, but in a place with few networks; ≈ 2 s of radio per scan). Confirm in a dense area | F2 |
| A3 | Stillness threshold for desk mode | F2, on the watch |

## esp32-watch fork

| # | Decision | Detail |
| --- | --- | --- |
| F1 | Life cycle with death | Health 0-100, critical ≤ 20, death after 24 h critical; if the user has been away ≥ 12 h it waits for the return and grants 3 h of grace (one per episode). Diary of 8 memories. Details in `FORK.md`. |
| F2 | Game time in UTC | Monotonic `pet_clock()`; an invalid or backwards RTC holds the retroactive computation. Night and days follow the time zone from `pet_set_utc_offset()`. |
| F3 | v5 save | Adds health, death, name and diary; v1-v4 migrate alive and with full health. |
