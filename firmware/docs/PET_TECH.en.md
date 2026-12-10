> **English translation** of [PET_TECH.md](PET_TECH.md), from the original ESP32Watch-Pet project by Sethyrus (MIT, <https://github.com/Sethyrus/ESP32Watch-Pet>). It describes upstream as of 2026-10-18; this fork's changes (life cycle, shell, apps, microSD, languages) are in [FORK.md](../FORK.md).

# Pet Tech: technical specification

Status: **game v2** (2026-10-18; see `DECISIONS.md`, R16–R28). Product in `PET_DESIGN.md`; decisions in `DECISIONS.md`. What was verified on 2026-10-17 (core code, test builds) is marked **[verified]**; what can only be measured on the watch, **[measure in F2]**.

## 1. Structure

```text
ESP32Watch-Pet/
├── components/
│   ├── pet_core/      Pure C99: state, rules, time, serialization. No ESP-IDF.
│   ├── pet_render/    Pure C99: palette, masks, face, animation, icons (pet_gfx), scene (pet_scene).
│   ├── pet_game/      Pure C99: deterministic minigames (logic + RGB565 drawing).
│   ├── pet_sound/     Pure C99: effects synthesizer and the creature's voice (16 kHz mono).
│   └── pet_app/       ESP-IDF: UI (LVGL), radio, persistence, power, speaker (uses watch_board).
├── tools/
│   ├── sim/           Contact sheets, scenes and game frames as PNG.
│   ├── uisim/         The real LVGL UI on the PC (SDL2 or scripted with PNG screenshots).
│   └── probes/        Measurement firmwares (not the app; see section 8).
├── tests/             Headless tests: engine, player and minigame bots (build with `cc`).
└── docs/
```

**Scene and games (v2):** `pet_scene` and `pet_game` draw into a 400×280 RGB565 buffer in PSRAM (double buffered) that the UI shows with an `lv_image`; the scene is redrawn only when something changes. `tools/uisim` builds `pet_ui*.c` untouched with a few shims (`bsp/esp-bsp.h`, `esp_heap_caps.h`, `esp_log.h`) and implements `pet_priv.h`. Firmware image: 1.10 MiB (fits in `factory`).

**Room (R26):** `pet_room_draw(g, ox, oy, sky)` draws the room in screen coordinates seen through a window, so all pieces match to the pixel:
- the fixed 410×502 background, with the wooden tray painted in;
- a dimmed copy for menus;
- the scene background, rebuilt when the sky changes;
- the HUD strip (pips and XP), rebuilt only when what it shows changes, double buffered.

All in PSRAM: about 1.6 MB with the scene buffers. At night `pet_room_night` is applied and the fixed background is rebuilt under the LVGL lock twice a day. Since everything is fixed and dark, the scene's anti-burn-in shift is removed: the creature moves by itself and the screen turns off after a few seconds.

**Particles (R23):** `pet_parts_t` (64 particles, in `pet_scene`) lives in `ui_task`. Effect requests arrive through a small queue protected by `pet_lock`, because both LVGL callbacks and `ui_task` request them. While particles are alive, the scene is redrawn every tick (40 ms).

**Sound (R22):** `pet_audio.c` has a task with a request queue (`pet_sound()` never blocks). On the first sound it opens the codec (`bsp_audio_codec_speaker_init` once, then `esp_codec_dev_open` at 16 kHz mono) and writes 256-sample blocks. After 1.5 s of silence it closes it, which also turns the amplifier off. `system_task` calls `pet_sound_off()` before turning the screen off. Codec volume per level: 0/62/76/90. `tools/uisim` plays it with SDL and `tools/sim/build/sim sounds <dir>` exports one WAV per effect.

`pet_core`, `pet_render` and `pet_game` include no ESP-IDF, LVGL or SDL headers: they receive time, randomness and inputs as parameters, so **the same code builds for the simulator, the tests and the firmware** (the pattern of pocket-tank and of `ESP32Watch-Fluid/components/fluid_engine` + `tools/host_bench`).

### `pet_core` API (real: `components/pet_core/include/pet_core.h`)

Summary; the header is the reference. Time in seconds of local time; sub-second events also receive a monotonic clock in ms. `pet_view()` fills `pet_render`'s `pet_view_t` and returns the recommended animation (`pet_core/pet_view.c` is the only place that includes `pet_render.h`). `pet_step` treats a gap > 5 min as absence (`pet_catch_up`); the app calls `pet_step` **only** with the screen on, and `pet_ingest_scan` in the background. v4 save, 654 B (v4 adds the volume): `pet_save`/`pet_load`/`pet_load_ab` (A/B with CRC; v1/v2→v3 and v3→v4 migrations tested, also with the watch's real save).

Original sketch:

```c
void   pet_init(pet_state_t *s, uint64_t seed, int64_t now_s);
void   pet_step(pet_state_t *s, int64_t now_s, const pet_inputs_t *in);   // active time; tolerates large dt
void   pet_catch_up(pet_state_t *s, int64_t now_s);                       // absent gap, a single step
void   pet_ingest_scan(pet_state_t *s, const pet_ap_t *aps, size_t n, int64_t now_s);
bool   pet_feed(pet_state_t *s, pet_food_t type, int64_t now_s);
void   pet_touch(pet_state_t *s, int64_t now_s);  /* and pet_shake, pet_usb_changed … */
int64_t pet_next_scan_s(const pet_state_t *s, const pet_env_t *env);      // scheduler
size_t pet_save(const pet_state_t *s, uint8_t *buf, size_t cap);
pet_load_t pet_load(pet_state_t *s, const uint8_t *buf, size_t len);      // checks CRC and migrates
void   pet_view(const pet_state_t *s, int64_t now_s, pet_view_t *out);    // what the renderer needs
```

- Deterministic: xorshift64* with its state inside the save; no `rand()` or `time()`.
- `pet_ingest_scan` receives the raw BSSID, **computes the salted hash inside** and discards it: no other layer stores it.
- Serialization in fixed-point integers (no `float`), so tests and firmware give the same results.

### `pet_render` API (sketch)

```c
void pet_render_creature(const pet_view_t *v, uint32_t t_ms, uint8_t *idx, int w, int h); // 48×48 indexed
void pet_blit_scaled_rgb565(const uint8_t *idx, int w, int h, int scale, const uint16_t *pal,
                            uint16_t *dst, int dst_stride);                               // ×6 nearest neighbour
const uint16_t *pet_palette_rgb565(void);
```

## 2. Installation: app or standalone, same binary

**[verified]** in `ESP32Watch-core/components/watch_board/watch_launcher.c`: `watch_launcher_is_available()` is true only if the running image is **not** in `factory` and `factory` exists; `watch_launcher_boot_once()` does nothing otherwise. So **no Kconfig is needed**: the same binary behaves as app or standalone depending on where it is flashed.

| | **App** (next to the others) | **Standalone** (only firmware) |
| --- | --- | --- |
| How it is flashed | the Launcher's `flash_all.sh`, slot **`ota_5`** (2 MB) | `idf.py flash` from this repo: writes the app to `factory` (0x20000, 1.5 MB) and a blank `otadata`; **replaces the Launcher** |
| `watch_launcher_is_available()` | `true` | `false` |
| PWR at the root | returns to the Launcher (`watch_launcher_exit()`) | does nothing (core convention, `ARCHITECTURE.md`) |
| Lives while... | the app is open; on reopening `pet_catch_up()` runs | always |
| Partition table | the shared one (unchanged) | the same |
| Going back | — | the Launcher's `flash_all.sh` reinstalls everything |

**Flash budget (design constraint): ≤ 1.5 MiB**, so standalone fits in `factory`. Measured with a test build [verified]:

| Image | Binary | Free in `factory` |
| --- | --- | --- |
| Template (no Wi‑Fi) | 0.72 MiB | — |
| Pet + default Wi‑Fi (with `esp_netif`/lwip) | 1.16 MiB | 22% |
| **Pet + scan-only Wi‑Fi** (config in section 4) | **0.99 MiB** | **34% (~530 KB)** |

Game, renderer and icons have ~530 KB of margin. If it ever did not fit, app mode would still work (2 MB slot) and standalone would need its own table, a decision that would go through the Launcher.

**Deep sleep: outside the MVP in both modes.** In app mode it is impossible (on wake the Launcher would boot, because `boot_once` points to `factory`). In standalone it would be possible, but `watch_board` only offers light sleep and core has measured neither deep sleep nor the power floor with the panel powered (ALDO2). Using the same path in both modes avoids two behaviours to test. Reconsidered only if F2 measurements justify it.

**Watch face/service inside the Launcher:** future. A dependency-free `pet_core` allows integrating it without a rewrite.

## 3. Display and rendering

**Decision: LVGL through core's supported path (`watch_display_start()`, "UI with LVGL" in `ARCHITECTURE.md`).** It is the mode in which `watch_power` manages sleep, touch off at rest and brightness [verified in `watch_power.h`]; apps with their own framebuffer (Fluid) have to copy that handling by hand (`rev.md`: Fluid has no inactivity sleep). A pet scene does not need 30 fps: animation advances in 80 ms steps (`STYLEGUIDE.md`).

- **Scene:** `pet_render` draws the creature in 48×48 indexed and `pet_blit_scaled_rgb565` scales it ×6 into a 288×288 RGB565 buffer (166 KB) in **PSRAM**, shown with an `lv_image` (or `lv_canvas`). Double buffer: draw into the hidden one without the LVGL lock, then swap + `lv_obj_invalidate()` with the lock held. Invalidate only when the frame changes.
- **Menus, pantry, settings, HUD:** LVGL widgets.
- **LVGL draw buffer: `buffer_lines = 20`** (2 × 410 × 20 × 2 B ≈ 33 KB of internal DMA RAM, against ~82 KB by default) to leave room for Wi‑Fi (section 5).
- **Test D1 [measured 2026-10-17, `tools/probes/scene_probe.c`]:** creature render 4.4 ms + `lv_refr_now` with flush of the 288×288 image in PSRAM **14 ms on average (max 17)** with `buffer_lines = 20`: ≈ 18 ms per frame, twice the margin of the target (≤ 40 ms). **Plan B** if not enough: core's second mode (`bsp_display_new()` + DMA bands like `ESP32Watch-Fluid/components/fluid_engine/fluid_render.c` / `ESP32Watch-Doom/components/doom_app/doom_port.c`), with LVGL only for menus. `pet_render` does not change, because it does not know which path the frame takes.
- Never `bsp_display_start()` (`GOTCHAS.md`, "BSP registers the panel as RGB").
- **Rounded corners** (~100 px radius, measured in pocket-tank): nothing important in them.
- **Against burn-in:** shift the scene 1–3 px every ~60 s; reduced brightness in desk mode. AOD does not exist in core; panel behaviour at very low brightness **[measure in F2]**.

## 4. Radio: passive, scan-only Wi‑Fi

**Configuration [verified by building]:** no `esp_netif` or lwip (no IP needed to scan), only the default event loop.

```c
wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
cfg.nvs_enable = 0;                               // Wi-Fi does not touch the shared NVS
esp_wifi_init(&cfg);
esp_wifi_set_storage(WIFI_STORAGE_RAM);
esp_wifi_set_mode(WIFI_MODE_STA);
esp_wifi_set_country_code("ES", false);           // channels 1–13
esp_wifi_start();
wifi_scan_config_t sc = { .show_hidden = true, .scan_type = WIFI_SCAN_TYPE_PASSIVE,
                          .scan_time.passive = PASSIVE_MS };
esp_wifi_scan_start(&sc, true);                   // blocking; only listens to beacons
esp_wifi_scan_get_ap_records(&n, recs);
esp_wifi_stop(); esp_wifi_deinit();               // radio and RAM freed until the next one
```

`sdkconfig.defaults` when the radio comes in (F2):
```
CONFIG_ESP_WIFI_IRAM_OPT=n
CONFIG_ESP_WIFI_EXTRA_IRAM_OPT=n
CONFIG_ESP_WIFI_RX_IRAM_OPT=n
CONFIG_LWIP_IRAM_OPTIMIZATION=n
CONFIG_SPIRAM_TRY_ALLOCATE_WIFI_LWIP=y
CONFIG_ESP_WIFI_SOFTAP_SUPPORT=n
CONFIG_ESP_WIFI_ENABLE_WPA3_SAE=n
```

- **Truly passive:** `WIFI_SCAN_TYPE_PASSIVE` sends no probes; `esp_wifi_connect()` is never called.
- **Time per channel:** the IDF default is 360 ms (`WIFI_PASSIVE_SCAN_DEFAULT_TIME`), about 4.7 s of radio for 13 channels [verified in the header]. Beacons go out every ~102 ms, so **120–200 ms** should be enough. Fixed in F2 by comparing APs detected at 120 and 360 ms with the probe.
- **Data crossing into `pet_core`:** `pet_ap_t { uint8_t bssid[6]; int8_t rssi; bool open; bool hidden; }` (open = `authmode == WIFI_AUTH_OPEN`; hidden = `ssid[0] == 0`). The SSID does not leave the radio module.
- **Scheduler:** `pet_next_scan_s()` decides by mode, night and battery; the firmware only executes. No scanning at night or with battery < 15%.
- **Hash:** SipHash-2-4 with a 16-byte key from `esp_random()` generated at first boot, stored in the save and truncated to 32 bits. Own implementation in `pet_core` (~40 lines; the reference algorithm is public domain). The key is never exported or logged.

## 5. Internal RAM

Static internal RAM (`idf.py size`, DIRAM of 341,760 B) [verified]:

| Image | DIRAM used | Free |
| --- | --- | --- |
| Template | 150.7 KB | 191 KB |
| Pet + default Wi‑Fi | 197.8 KB | 144 KB |
| **Pet + scan-only Wi‑Fi** | **177.2 KB** | **164.6 KB** |

**Measured on the watch [2026-10-17]:** with LVGL (`buffer_lines = 20`) and the scene started, **165.6 KB** of internal RAM remain free. With Wi‑Fi started they drop to ~89 KB and the **minimum during the scan was 86 KB** (criterion ≥ 30 KB: plenty); on `deinit` the 64 KB come back. **Stacks:** `pet_render_creature` uses ~5.5 KB of stack (layer buffers); drawing tasks need **≥ 8 KB** and `CONFIG_ESP_MAIN_TASK_STACK_SIZE=8192` if drawing from `main` (with the default 3.5 KB the stack overflows).

At run time those ~165 KB are shared among the LVGL buffers (~33 KB with `buffer_lines = 20`), task stacks and the Wi‑Fi heap while scanning **[measure in F2]**. Core already saw with BLE that going down to ~12 KB freezes the app without warning (`GOTCHAS.md`, "BLE and internal RAM"). Rules:
- Always check the return of `xTaskCreate` and `esp_wifi_init`; on failure, skip the scan, never block.
- Log `heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL)` on every scan; **F2 criterion: minimum ≥ 30 KB** during a scan with the UI active.
- Large buffers (scene, LVGL heap) in PSRAM.

## 6. Power, sleep and tasks

**Core semantics [verified in `watch_power.h`]:** `watch_power_sleep(timeout)` **turns the screen back on** when waking, also by timeout. So it **cannot be used for background scanning**. `watch_power_screen_off(timeout, stay_awake)` is used instead: panel off and LVGL paused; while `stay_awake()` returns `true` the chip does not sleep; when it returns `false` it enters light sleep (waking every ~200 ms to check PWR) **without turning the screen on**. On USB the chip does not sleep (USB-Serial-JTAG), which suits desk mode. **On USB `stay_awake()` is never called** (verified on the watch, R12): `radio_task` also checks the schedule every 5 s while the screen is off and saves the game when the scan ends; on battery the ticks stop in light sleep and `stay_awake()` drives the schedule.

Scanning pattern with the screen off:
1. `system_task` calls `watch_power_screen_off(0, pet_stay_awake)` when inactivity expires.
2. `pet_stay_awake()` (called on every ~200 ms wake) compares `esp_timer_get_time()` with the next scan time; if due, it tells `radio_task` and returns `true` until the scan ends and the game is saved. `esp_timer` is used because it advances during light sleep; `vTaskDelay` is not trusted across sleep.
3. BOOT or PWR wake the screen; touch does not (core decision, consistent with the Launcher).

| Task | Role | LVGL |
| --- | --- | --- |
| `pet_task` | owner of `pet_state_t`: `pet_step`, scan ingestion, saving | never takes the lock |
| `ui_task` | `pet_view` → render → buffer swap; widgets | `bsp_display_lock(timeout)` **with timeout**, because `watch_power_*` holds the lock during sleep |
| `radio_task` | on-demand radio cycle | no |
| `system_task` | buttons (`watch_boot_debouncer_*`, `watch_pwr_key_take_short_press`), inactivity, `watch_power_screen_off`, mode detection | no (a `watch_power` requirement) |

Other `watch_board` pieces (v0.5.1):
- `watch_battery_read()` → `usb`, `percent`: desk and low-battery detection (at most one read per second).
- `imu_service_read()` (polled at ~20 ms) only with the screen on or in short windows: tap/shake/raise and **own stillness** (acceleration deviation < threshold for 60 s; not in core).
- `watch_rtc_*`, `watch_nvs_init()`, `watch_power_quiet_peripherals()` at boot, `watch_display_set_brightness()`.
- **No AXP2101 register is written** (`PMU_SAFETY.md`).

## 7. Persistence

- NVS, namespace **`pet`**, `watch_nvs_init()`, never erased.
- **A/B double copy** (`save_a`, `save_b`): header `{magic, version, seq, len, crc32}` + payload. The older copy is written; on read the one with the highest `seq` and a valid CRC is taken.
- **Versioning:** the payload only grows at the end (pocket-tank); semantic changes bump `version` and go through migrations in `pet_core`, tested with golden saves.
- Size < 1 KB (stats ~64 B; pantry 20 × 5 B; familiarity 64 × 5 B; key 16 B).
- **When:** on events (eating, evolving, mode change, after scanning, before sleeping and before `watch_launcher_exit()`) with ≥ 30 s between writes, plus a heartbeat every 10 min.
- **Clock:** RTC instant (local time without zone). If `watch_rtc_time_was_lost()` or time goes backwards, `dt = 0`.

## 8. Measurement on the watch (first F2 milestone)

The radio probe is in `tools/probes/radio_probe.c` (built and validated in a copy of Pet; not part of the app). It measures init/scan/deinit time, APs detected and internal heap with the UI started.

| Test | What it measures |
| --- | --- |
| R1 | Probe at 120 and 360 ms per channel: APs detected, times, minimum internal heap (criterion ≥ 30 KB). **Done:** 120 ms → 3-4 APs in 1.6 s; 360 ms → 4 APs in 4.7 s (init 150 ms, deinit 13-60 ms); minimum heap 86 KB. There were only 3-4 APs at the test site: repeat in a dense area before settling on 120 ms |
| E0 | Baseline: `watch_power_screen_off` on battery, no radio |
| E1 | Passive scan every 5 min with init/deinit |
| E2 | Scan every 15 min |
| D1 | LVGL: flush time of the 288×288 scene (target ≤ 40 ms). **Done:** 14 ms (max 17) |

**Power diary (R14):** the app writes one row per hour to NVS (mV, %, scans, USB/screen/boot); `python tools/read_log.py` reads it from the watch and computes mV/h between consecutive hours on battery, without test firmware. It is the normal path for E1/E2: wear the watch for some days and read it afterwards.

Core's power method: voltage trend (mV/h), ≥ 3 h per test, on the wrist. **Target: wrist scanning adds ≤ 25% over E0.** That sets the frequency; if not reached at 15 min, scans are spaced out or conditioned on movement.

Tests are flashed in **`ota_4`** (core's test slot) and launched from the Launcher. **They are never left flashed without saying so**; at the end the slot is erased or the normal setup reinstalled.

## 9. Cross-repository work (once there is playable firmware)

- Launcher: `pet ota_5 ../ESP32Watch-Pet` in `apps.conf` and an entry in `KNOWN[]` (`components/launcher/os_apps.c`).
- Core: a row in the repo table of `workspace/AGENTS.md`; the `pet` namespace in `docs/ARCHITECTURE.md`; Wi‑Fi and power findings to core's `docs/` (Wi‑Fi had never been used on the watch).
- `ESP32Watch-core/tools/check_apps.sh` without warnings.

## 10. Risks

| Risk | Status | Mitigation |
| --- | --- | --- |
| Binary > 1.5 MiB | measured: 0.99 MiB with Wi‑Fi | scan-only config; watch `idf.py size` in every phase |
| Internal RAM with Wi‑Fi + LVGL | static measured; runtime in R1 | `buffer_lines = 20`, Wi‑Fi in PSRAM, init/deinit per scan, check returns |
| Scanning without turning the screen on | solved in design | `watch_power_screen_off` + `stay_awake` |
| Scan power | not measured | E0–E2 before fixing frequencies |
| Scene smoothness with LVGL | not measured | D1; plan B with own framebuffer without touching `pet_render` |
| Art quality | — | contact sheets + guide + checkpoints (`STYLEGUIDE.md`) |
