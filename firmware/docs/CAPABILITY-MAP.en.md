> **English translation** of [CAPABILITY-MAP.md](CAPABILITY-MAP.md), from the original ESP32Watch-Pet project by Sethyrus (MIT, <https://github.com/Sethyrus/ESP32Watch-Pet>). It describes upstream as of 2026-10-18; this fork's changes are in [FORK.md](../FORK.md).

# Capability Map: ESP32Watch-Pet

Status: **phase 3 (game v2) in progress.** Modules, build order and exit gates of each phase. Details in `PET_DESIGN.md` (product), `PET_TECH.md` (technical) and `STYLEGUIDE.md` (art).

## Modules

| Module | Responsibility | Depends on |
| --- | --- | --- |
| `pet_core` | State, rules, pantry, decisions, mood, evolution, absence time, versioned serialization. Pure C99; no hardware; deterministic. | — |
| `pet_render` | Palette, masks, face, animation, icons → indexed buffer. Pure C99. | `pet_core` data contract (`pet_view_t`) |
| `tools/sim` | Headless tests, PNG/strip contact sheets, interactive SDL2 window, fast-forward time. | `pet_core`, `pet_render` |
| `pet_app` (HAL/UI) | LVGL UI, touch, buttons, IMU, RTC, battery, NVS, sleep on top of `watch_board`. | `pet_core`, `pet_render` |
| `pet_app` (radio) | Passive Wi‑Fi scan, salted hash, scheduler. | `pet_core` |
| `pet_app` (modes) | App and standalone mode (detected with `watch_launcher_is_available()`), desk/wrist detection. | HAL, radio |

## Phases

### Phase 0: art (highest risk, goes first) — **done (C0–C4 approved on 2026-10-17)**
1. Minimal simulator + contact-sheet generator with the first test creature.
2. **C0:** style guide + moodboard + palette approved.
3. **C1:** baby and juvenile with the full face. **C2:** the two adults and variants. **C3:** strip animations.
4. **C4 (phase exit):** reference sheet approved with 4 stages, ≥ 2 adults and basic animations; approved sheets saved.

Result: `components/pet_render` (egg, blob baby, pear juvenile, Homebody and Explorer adults, polished/clumsy/rare variants, 8 expressions, idle/bounce/eat/sleep animations), `tools/sim` (`make check`, `make sheets`) and the reference sheets in `docs/art/approved/`. Left for later: food icons, cracked egg on hatching, interactive SDL2 window.

### Phase 1: engine on the PC — **done** (A1–A10 green)
1. `pet_core`: state, pantry, familiarity by BSSID, food, mood, decisions, evolution, care mistakes.
2. Absence time (`pet_catch_up`), night, A/B serialization with migration.
3. Multi-week tests with different diets.
- **Exit:** criteria A1–A10 of `PET_DESIGN.md` green; values calibrated (P8).

Result: `components/pet_core` (~16 KB of code, 0 B of static RAM, built for xtensa without warnings), `tests/` (`make -C tests test` and `make -C tests asan`; 9,728 checks) and the calibration in `PET_DESIGN.md`, section 14. Decisions R5–R9 in `DECISIONS.md`.

Phases 0 and 1 can overlap once `pet_view_t` (what the renderer needs from the state) is fixed.

### Phase 2: firmware
Order:
1. **Tests on the watch** R1 (radio probe) and D1 (LVGL flush of the scene) in `ota_4`: **done on 2026-10-17, both passed** (minimum heap 86 KB against ≥ 30; flush 14 ms against ≤ 40). `ota_4` erased and `otadata` blank. Size with Wi‑Fi already measured: 0.99 MiB.
2. **Power** E0–E2 (`PET_TECH.md`, section 8): sets the scan frequency (T10, T11).
3. Bring-up: scene via `lv_image`, touch, gestures, buttons, RTC. **Done (2026-10-17, tested in `ota_4`).**
4. Real radio → `pet_ingest_scan`; persistence in A/B NVS. **Done**; on USB with the screen off it scans every 60 s (R12).
5. Mode detection (USB = desk), sleep, night. **Done** except greeting and IMU (R11). **Untested:** the battery path with the screen off (`stay_awake` in light sleep) for hours.
6. Check both install modes with the same binary (`ota_5` and `factory`). **App in `ota_5`: done** (2026-10-18; the Launcher lists it as Pet, it boots with the saved game and PWR returns to the Launcher). **Standalone in `factory`: pending.**
7. Registration in the Launcher and cross-repository work (`PET_TECH.md`, section 9). **Done:** `apps.conf`, `KNOWN[]`, core tables and GOTCHAS, flashed with `flash_all.sh pet` and `launcher`; `ota_4` erased; `check_apps.sh` without warnings.
- **Exit:** playable MVP on the watch; power measurements documented in core `docs/`.

### Phase 3: game v2 (R16–R21) — in progress since 2026-10-18

| # | Step | Status |
| --- | --- | --- |
| 1 | Engine v3 (`pet_core`): needs, coins, droppings, sickness, wishes, level, branches by training, generations; v3 save with migration | **Done.** B1–B9 green with bots. |
| 2 | Minigames (`pet_game`): Catch, Memory, Weights | **Done.** B10 green. |
| 3 | Art: Sage and Strongman adults, accessories, icons, scene (`pet_gfx`, `pet_scene`) | **Done.** Sheets in `make -C tools/sim sheets` and `build/sim scenes`. |
| 4 | v2 interface and `tools/uisim` simulator | **Done.** Full walkthrough in `make -C tools/uisim shots`. |
| 5 | On the watch | **Installed in `ota_5`** on 2026-10-18. Boots, migrates the real save (becomes juvenile, level 4), scans and saves. **Pending:** the user's feel test: game touch, smoothness and clarity. |
| 6 | Affection, part one (R22–R25) | **Done:** typography with accents, sound with volume and the creature's voice, random particles, free bread and a greeting at power-on. Installed in `ota_5`. |
| 7 | Look (R26) | **Done:** the user chose A ("pocket toy") among three mock-ups; applied to the interface, scene, menus and games. |
| 8 | Living scene and minigames (R27, R28) | **Done:** activities based on training, gaze following the finger; precision Weights, Memory with dance and rhythm, Catch with streak and sunset; difficulty by level. **Pending:** test on the watch. Later: daily challenge, IMU in Catch (needs turning off `imu_service` in core) and standalone in `factory`. |

## Outside the MVP

BLE and Wi‑Fi/BLE axis, voice, social, Launcher watch face, wake on wrist raise.
