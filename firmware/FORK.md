# ESP32Watch-Pet fork for the smartwatch

Base of the smartwatch firmware and of the **Pet** app described in [Tamagochi.md](../docs/en/apps/Tamagochi.md). Hardware in [Components.md](../hardware/Components.md). All credits and licences are in [CREDITS.md](../CREDITS.md).

## Origin

| Item | Value |
| --- | --- |
| Upstream | [ESP32Watch-Pet](https://github.com/Sethyrus/ESP32Watch-Pet) by Sethyrus |
| Starting commit | `d1027771408a7aec673f89024a13e8c8109a9f11` (2026-10-19, "Pet: draw the wardrobe and album pictures off the LVGL task") |
| Licence | MIT, unchanged ([LICENSE](LICENSE)) |
| Stack pinned upstream | ESP-IDF 5.5.4, LVGL 9.3.0, BSP `waveshare/esp32_s3_touch_amoled_2_06` ^1.0.6, `watch_board` from [ESP32Watch-core](https://github.com/Sethyrus/ESP32Watch-core) v0.5.1 ([main/idf_component.yml](main/idf_component.yml), [dependencies.lock](dependencies.lock)) |

This folder is a copy of the upstream tree at that commit, without the git history. To keep a fork on GitHub, fork the upstream repository and replace its contents with this folder. To bring in fixes from upstream, compare with `git diff d102777..<new>` in the upstream repository.

The upstream documents (`docs/`, `AGENTS.md`, `README.md`) are in Spanish and describe the original game; English translations sit next to them (`*.en.md`). The fork's differences are described here.

## Status

On 2026-12-05 the firmware is installed on the board and tested: watch face, Apps menu with six apps (Tamagochi, Labirinto, Timer, Meteo, Studio, Galleria), microSD, languages. Image of 1.43 MiB with 75 KB free in the `factory` partition. Engine tests (`make -C tests test`) and simulator scripts pass.

| Phase of Tamagochi.md | Status |
| --- | --- |
| 1. Fork and check the original | **Done.** Upstream tests pass, UI simulator without ESP-IDF or SDL2, ESP-IDF 5.5.4 build with the dependencies in `dependencies.lock`, installed on the board. |
| 2. Life cycle | **Done** and installed: health, illness, critical state, recovery, death, diary, rebirth, grace, game clock and v5 save with migration. |
| 3. microSD packs | To start. |
| 4. Integration into the watch firmware | **Done**: shell with watch face and Apps (below). |
| 5. Build and acceptance | In progress: long battery tests missing. |

## Life cycle (phase 2)

Everything lives in `components/pet_core`, in C99 without ESP-IDF, so the tests run on the PC.

### Rules

- **Health** from 0 to 100. Every hour it loses 2 points for hunger (satiety ≤ 15), 3 for illness and 1 for dirt (hygiene ≤ 10 or at least 3 droppings). At night losses are halved. If none of these causes is active, it recovers 4 points an hour.
- **Critical state** when health falls to 20 or less. The pet asks for medicine, has a sad face, does not play minigames and stays on the ground. It leaves the critical state when health exceeds 35.
- **Cures**. Medicine can be given without illness when the pet is critical: it cures and adds 25 health points. Each meal in the critical state adds 3 points, and removing the causes starts recovery.
- **Death** after 24 hours in the critical state. The recorded cause is the one that lasted longest during the episode: hunger, illness or dirt. When dead the pet accepts no actions, time passes without effect and `pet_rebirth()` starts a new egg.
- **Grace**. If the user has not interacted for at least 12 hours, the deadline does not kill: the pet waits for the return. At the first interaction, or when the app calls `pet_user_seen()`, 3 hours open to cure it. Each critical episode has one grace only. An absence with the device off follows the same rule.
- **Diary**. Keeps the last 8 memories with name, stage, branch, variant, generation, cause and birth and end dates. Deaths and "Nueva generación" farewells (`END_FAREWELL`) go there. An egg that never hatched leaves no memory.
- **Name**. Each pet gets a 2- or 3-syllable name derived from the view seed. Games migrated from an earlier version get the same name.
- A new egg and a new generation keep coins, accessories, signals, album and diary.

The values are in `pet_core.c`, in the "fork: health and death" section. The bots in `tests/test_core.c` use these values as reference. With one addition, the "neglect" bot (one visit every 3 days) gives medicine when the pet is critical: it survives and becomes adult on day 11 as upstream. A pet without care but with the user present dies in 3–6 days.

### Time

Upstream used the RTC's local time. The fork uses **UTC time** and a time zone set by the app:

- `pet_clock(s, rtc_utc, rtc_valid, mono_ms)` returns the game time to pass as `now_s` to every other function. It never goes back. With an invalid or backwards RTC, time advances only with the monotonic counter and the retroactive computation is held, without consuming the interval. When the RTC returns to a valid value (network time, manual setting), the game resumes from there and applies the absence once. RTC drift up to 2 minutes backwards is tolerated.
- `pet_clock_reset()` when the app opens or at reboot: the next call re-anchors the session.
- `pet_set_utc_offset(s, seconds)` with the current time zone, daylight saving included. Night, daily visit, cake and scan planning follow local time. A clock change does not move game time. The time zone is not saved: set it after loading.
- Each interval is applied once: `last_s` is saved with the state, so after a restart the game resumes from the last valid state.

### Save v5

`PET_SAVE_VERSION` is 5. To the v4 fields it adds health, critical state and grace, death, name and diary. The game takes 693 B, up to 893 B with a full diary, within the 1024 B limit. v1–v4 games, including the real `tests/fixtures/watch_v2_a.bin`, load alive, in full health, with the name derived from the seed and an empty diary. Progress, album forms and coins are unchanged. Loading rejects out-of-range health, names without terminator or with non-printable characters, and invalid diary entries. Upstream's A/B double slot (`pet_store.c`) guarantees recovery after an interrupted write.

### New API

`pet_health`, `pet_is_critical`, `pet_is_dead`, `pet_crit_left_s`, `pet_in_grace`, `pet_user_seen`, `pet_rebirth`, `pet_memory`, `pet_make_name`, `pet_clock`, `pet_clock_reset` and `pet_set_utc_offset`. New codes: `FEED_DEAD`, `PLAY_DEAD`, the events `EVT_CRITICAL`, `EVT_RECOVERED`, `EVT_DIED` and `EVT_GRACE`, and the `END_*` causes. Documentation in [pet_core.h](components/pet_core/include/pet_core.h).

## Tests

```bash
make -C tests test
```

`tests/test_life.c` covers growth, illness, recovery, death, diary, rebirth, grace, absences with the device off, lost RTC, backwards RTC, daylight saving, restarts before and after saving, v4 → v5 migration, validation and a fuzz with death and rebirth. With sanitizers:

```bash
make -C tests asan
```

## Simulator without ESP-IDF

`tools/uisim` looks for LVGL in `managed_components/lvgl__lvgl`, the folder created by `idf.py`. If it is missing it uses `tools/uisim/third_party/lvgl-9.3.0`. That copy comes from the GitHub archive of tag `v9.3.0` (88 MB, sha256 `4933becf…0d32e7`), from which only `lvgl.h`, `lv_version.h`, `lvgl_private.h`, `src/` and the licence are extracted, 24 MB in all. The `third_party/` folder is excluded from git.

Without `sdl2-config`, the simulator builds with the stand-in `tools/uisim/nosdl/SDL.h`. In this mode scripts and PNG screenshots (`make shots`) work, but not the interactive window (`make run`) or audio.

## Life-cycle interface

The texts follow the rest of the upstream UI, written in Spanish, and are translated by the language files (see "Languages" below).

- **Main screen**: when the pet is critical a red box with a heart and the time left appears at the top right. The speech bubble asks for medicine. The warnings are "¡Está grave! Dale medicina" (critical, give medicine), "¡Aguanta! Cúralo pronto" (hold on, cure it soon) when grace opens, and "¡Se ha recuperado!" (recovered).
- **Estado** (status): a fifth bar, *Salud* (health). The first line shows the name and, if the pet is critical, the time left in red ("Grave" or "Última ocasión", last chance, during grace).
- **Comer** (eat): medicine becomes "cura y da salud" (cures and heals) and can be given to a critical pet that is not ill.
- **Más** (more): new *Diario* (diary) entry. The buttons are slightly lower, so "Nueva generación" also fits in the box.
- **En recuerdo** (in memory): on death it covers the screen, even during a minigame. It shows a tombstone with name and generation, the form reached, lifetime and cause, plus the *Nuevo huevo* (new egg) and *Diario* buttons. It has no "Volver" (back): PWR leaves as from the main screen and BOOT does nothing, so an egg is not started by mistake.
- **Diario** (diary): lists up to 8 memories with name, form, cause and lifetime. Without memories it shows "Aún no hay recuerdos" (no memories yet).

### Shell and apps

At boot the **watch face** appears (`components/pet_app/pet_ui_face.c`). Swiping left goes to **Apps**, a two-row icon grid with *Tamagochi*, *Labirinto*, *Timer*, *Meteo*, *Studio* and *Galleria*; swiping right, or PWR, goes back to the watch face. The logic is in `components/pet_app/pet_ui_shell.c`, where each app has its own LVGL screen.

- **Watch face**: battery at the top, the large time below, weather at the bottom in a dark box; behind them, a photo. The centre stays free for the photo's subjects. It is a single opaque RGB565 image in PSRAM (wallpaper, box, time, icons and temperature), recomposed in C once a minute or when weather or battery change. LVGL copies only that: no transparency, layers or transforms, so swiping stays smooth. Only the text lines are LVGL labels.
  - **Wallpaper**: `components/pet_app/wallpapers/sfondo.jpg`, an original pixel-art sunset (410×502), made from `sfondo.png` and saved as a baseline JPEG at quality 65 (31 KB). Since 2026-12-05 it is no longer in the firmware (31 KB of flash freed): copy it to the microSD's root as `/sfondo.jpg`. At boot the card is mounted and the wallpaper (the one chosen in Galleria, otherwise `/sfondo.jpg`) is read and decoded once with TJpgDec, the copy inside LVGL (`CONFIG_LV_USE_TJPGD`), called directly. LVGL's JPEG image decoder is removed with `lv_tjpgd_deinit()`, because for each image it used 4 KB of the LVGL task's stack and overflowed it (repeated reboots at the first test). A 30% dark veil over the wallpaper keeps white text readable even on a photo. lodepng is off, saving 23 KB. Without a card, or without a readable file, the watch face has a plain dark background. Wallpapers are changed with the Galleria (baseline JPEG, not progressive; the ideal size is 410×502).
  - **Battery**: at the top centre, above the time, a pixel icon with the level and a bolt while charging. Below is the text: "82%", "45% - charging", "100% - charged" (USB and charge complete), "60% - USB, not charging", or "USB powered" with a plug if there is no battery. Below 15% icon and text turn red. The data come from `watch_battery_read()`: percentage, USB and the `WATCH_BATTERY_CHARGING` state (`g_batt_charging`, new). They are read every 30 s with the screen on and as soon as the screen turns on. The image is recomposed only when they change.
  - **Time**: on the same connection the RTC is set to local time: the HTTP `Date` header plus the location's `utc_offset_seconds` (`timezone=auto`, so with daylight saving). `s_rtc_lost` is also cleared. `TZ` stays unset, as upstream.
- **Meteo** (`pet_ui_sync.c`, app; `pet_weather.c`, network): no automatic connections. See [Meteo.md](../docs/en/apps/Meteo.md).
  - The main screen shows Wi‑Fi, postcode with the town found and the last sync, then the *Sync*, *Wi‑Fi* and *Postcode* buttons. BOOT syncs, PWR goes back one screen.
  - *Wi‑Fi* runs an active scan and lists the networks, strongest first. Tapping a protected network opens the LVGL keyboard for the password (*Show*/*Hide*). OK saves and syncs at once, to test it. Wi‑Fi errors become "Network not found", "Wrong password?" or "Connection failed". Network names appear only on screen: the log reports only their count.
  - *Postcode*: number pad, 5 digits. At the first sync after a change the postcode is looked up on OpenStreetMap Nominatim (`postalcode=…&country=it`), which returns coordinates and town; the result is saved. Accents are stripped from town names (a leftover from the pixel fonts, which lacked them).
  - *Sync*: Wi‑Fi connection, postcode lookup if needed, weather from Open-Meteo and time, then the radio turns off. The job runs in `radio_task` (`net_request()` → `net_run()`), never together with a pet scan, and holds `s_scanning`, so on battery the chip stays awake until it ends.
  - NVS (namespace `watch`) keeps `ssid`, `pass` (in clear text: NVS is not encrypted), `cap`, `place`, `lat` and `lon`. No credential is in the code.
  - The watch face shows "Set Wi‑Fi and postcode in the Meteo app" while they are missing, then "No data: Meteo app, Sync".
- **Studio** (`pet_ui_studio.c`, app; `pet_media.c`, microSD and server; `NET_SERVE` job in `pet_weather.c`): see [Studio.md](../docs/en/apps/Studio.md).
  - On open it asks `radio_task` for `NET_SERVE`: the Meteo app's Wi‑Fi, power saving off, then `media_server_start()`. The job loops until the app calls `net_serve_stop()`, Wi‑Fi is lost for good or 10 minutes pass without requests; then server and Wi‑Fi turn off. `shell_busy()` keeps the screen on meanwhile.
  - `esp_http_server` at priority 2, 4 sockets: `GET /api/state` (`{"still": true, "width": 410, "height": 502, …}`), `POST /api/upload` (multipart read in 4 KB blocks, written to `/sdcard/upload/upload.tmp` and then renamed; JPEG only, at most 3 MB and 32 files), `GET /*` from the files in `/sdcard/www` (prefers the `.gz`; `assets/` with immutable cache, the rest `no-cache`). Without `/www` it serves a built-in page that crops a photo in the browser.
  - `CONFIG_HTTPD_MAX_REQ_HDR_LEN=1024`: browsers send long headers.
- **Galleria** (`pet_ui_gallery.c`): see [Galleria.md](../docs/en/apps/Galleria.md).
  - Jobs of the `media` task (priority 2, created on first use): `MEDIA_LIST`, `MEDIA_PREVIEW`, `MEDIA_SET_WALLPAPER`, `MEDIA_DELETE` (`media_request()`, state in `g_media`). The UI only reads `g_media`; the LVGL lock is needed only by `face_set_wallpaper()`.
  - `face_decode_jpeg()` (in `pet_ui_face.c`) decodes into any buffer, with integer scaling for large photos; watch face, preview and wallpaper change use it.
  - microSD: `bsp_sdcard_mount()` on first use, never formatted (`# CONFIG_BSP_SD_FORMAT_ON_MOUNT_FAIL is not set` in the defaults). The chosen wallpaper is in NVS (`watch`/`wall`): at boot `media_wallpaper_load()` reads it before `face_build()`, otherwise `/sfondo.jpg` applies.
- **Font**: one only, Cantarell (`fonts/pet_fonts.h`, OFL in `fonts/OFL.txt`), 4 bpp: `pet_font_s/m` Regular 17/20 px, `pet_font_l` Bold 26 px, `pet_font_clock` Bold 60 px. It replaces upstream's Jersey pixel fonts and Montserrat 14/16/20/28 (Maze, keyboard, postcode field). `shell_init()` sets it as the theme font, so it also applies to widgets without a font; LVGL's default font is UNSCII 8, which never shows. The glyphs take 58 KB.
- **Languages** (`pet_i18n.c`, `pet_ui_lang.c`; card contents in [sdcard/README.md](sdcard/README.md)):
  - gettext style: every UI text is written in the code in its source language (Spanish for Tamagochi, minigames and Maze, Italian for the rest) inside `T("…")`; the text itself is the key. Static arrays and engine code use `N_("…")`, and the UI translates them when shown. Network and microSD messages (`g_net.msg`, `g_media.msg`) are translated by the UI.
  - At boot, before building the screens, `media_lang_boot()` reads `/sdcard/lang/<code>.json` (code in NVS `watch`/`lang`, otherwise `config.json`) into a hash table in PSRAM: `T()` is a lookup without allocations. A translation whose `%` conversions differ from the key's is dropped.
  - Changing language saves the choice and restarts the watch: the simplest and safest way to rebuild every screen.
  - Characters outside Latin-1 (Japanese): `"font": "ja"` loads `ja_s/m/l.bin` (LVGL binary fonts, `CONFIG_LV_USE_FS_MEMFS`) as the `fallback` of `pet_font_s/m/l`. That is why the four `lv_font_t` in `fonts/` are no longer `const`.
  - Tools: `tools/i18n/translations.py` generates the files from a table (text, it, en, es, de, ja); `tools/i18n/check.py` lists the 321 keys and checks the files (missing keys, wrong `%`, characters without a font; `--chars` gives the characters for `lv_font_conv`). The Japanese fonts come from Droid Sans Fallback (Apache 2.0) with only the 274 characters used:

    ```bash
    CH=$(python3 tools/i18n/check.py --chars sdcard/lang/ja.json)
    npx lv_font_conv@1.5.3 --bpp 4 --size 20 --no-compress --format bin \
      --font /usr/share/fonts/truetype/droid/DroidSansFallbackFull.ttf --symbols "$CH" -o sdcard/lang/ja_m.bin
    ```

    (17 px for `ja_s`, 26 px for `ja_l`.)
  - Copying to the card without taking it out: [tools/sdwriter](tools/sdwriter/README.md), a small app that receives files over the USB cable.
  - Cost: about 9 KB of flash; at boot under 10 ms for the file, about 150 KB more PSRAM with Japanese.
- **Buttons**: `system_task` passes BOOT and PWR to the shell, which forwards them to the app on screen. PWR at an app's root returns to Apps, PWR on Apps returns to the watch face. PWR on the watch face does what upstream did at the root: turns the screen off, or returns to ESP32Watch-Launcher if installed. BOOT on the watch face opens Apps, BOOT on Apps opens the Tamagochi; if the Timer is ringing, BOOT opens the Timer.
- **Tamagochi**: opened and closed with `pet_ui_open()` and `pet_ui_close()`. While not on screen it does not draw, and the elapsed time is caught up on reopening.
- **Labirinto (Maze)**: [ESP32Watch-Maze](https://github.com/Sethyrus/ESP32Watch-Maze) by Alex Navarro (Sethyrus) at commit `428433f` (MIT, licence and design document in `docs/maze/`), copied into `components/maze_game`. See [Maze.md](../docs/en/apps/Maze.md).
  - It has a new hosted mode, `maze_game_open()` and related functions: the shell gives it the screen and the buttons, and the "Salir" (exit) button returns to Apps.
  - On first open it calibrates the IMU (about 0.7 s, watch still).
  - During a game the screen stays on, since it is played by tilting the watch without touching it. Leaving the app or turning the screen off pauses the game.
  - The state (about 40 KB) is in PSRAM, to leave internal RAM to Wi‑Fi (`CONFIG_SPIRAM_ALLOW_BSS_SEG_EXTERNAL_MEMORY`).
  - Titles and texts use Cantarell (`pet_font_l` and `pet_font_s`) instead of upstream's Montserrat.
  - The standalone start `maze_game_start()` is unchanged.
  - **Adventure**: floor and walls are one image painted in C (`adventure_paint()`), instead of upstream's 384 LVGL objects.
  - Note: `imu_service` cannot be turned off (decision R11), so after the first game the sensor stays on.
- **Timer** (`pet_ui_timer.c`, texts in Italian): see [Timer.md](../docs/en/apps/Timer.md).
  - **Pomodoro**: 25 minutes of work and 5 of break, with a long 15-minute break after 4 sessions. Pause/Resume, Stop and Skip buttons.
  - **Quick timers**: 1, 3, 5, 10, 15 and 30 minutes.
  - The countdown uses the monotonic counter and keeps running in any app; on Apps it shows under the title.
  - With the screen off, `watch_power_screen_off()` receives the time left and turns the screen on when it expires.
  - At the end the shell opens the Timer, which rings every 2 seconds for a minute and keeps the screen on until OK, Start, Stop, PWR or BOOT is pressed.
  - The alarm uses `pet_sound_alarm()`: it sounds even with the Tamagochi's volume at zero or with the pet asleep, at least at medium level. Before, it followed that volume, which was zero on the board: that is why the Pomodoro was silent.
  - BOOT runs the main action: Pomodoro, pause and resume, next phase, OK.
- **Simulator**: scripts start from the pet. Extra commands: `apps` shows the menu, `face` the watch face, `open N` opens an app (3 Meteo, 4 Studio, 5 Galleria), `weather none|noconfig|error|ok CODE TEMP10 DAY [AGE_S]` sets the weather, `net ok|fail` ends the fake network job in progress, `type TEXT` types into the open field and presses OK. The wallpaper is read from the repository file. The scripts are `scripts/apps.txt`, `scripts/face.txt`, `scripts/meteo.txt`, `scripts/battery.txt` and `scripts/media.txt`; `charging 0|1` sets the charging state. For Studio and Galleria: `net ok` starts the fake server, `upload NAME` simulates an upload from the Studio, `card N` puts N images on the fake card, `studio_www 0|1` says whether the Studio is on the card. `UISIM_LANG=xx` picks a language.

### Wiring in `pet_app.c`

- `pet_now_s()` goes through `pet_clock()` in a separate critical section. The test speed still works. After a restart from the test speed time does not go back: it advances with the monotonic counter until real time catches up.
- The time zone comes from `TZ` at boot and every hour, with `pet_set_utc_offset()`. While the firmware does not set `TZ` it is 0, as upstream, which keeps local time in the RTC.
- RTC to be reset (`watch_rtc_time_was_lost()`): no retroactive catch-up. `pet_clock_lost()` is no longer called.
- At boot: one step to apply the absence, then `pet_user_seen()`. The same happens every time the screen turns on, in `pet_ui_wake()`.
- `pet_save_soon()` (new in `pet_priv.h`) forces a save on critical state, recovery, grace, death and new egg.

## Performance and image size (2026-12-05)

- **Pet Wi‑Fi scans off** (decision of 2026-12-05, `PET_WIFI_SCANS 0` in `pet_app.c`): `scan_due()` always answers no, so Wi‑Fi turns on only for the Meteo and Studio apps. The pet no longer receives "señales" (signals), with what follows (coins, treats, Radar and Pith-helmet accessories, the "see a new signal" wish). If turned back on, the next point applies.
- **Pet scans only with the screen off.** On USB one started every minute even with the screen on: the radio stayed busy for about 2 seconds and touch froze. Now `system_task` no longer requests them; they start as soon as the screen turns off (`stay_awake()` on battery, `radio_task` on USB).
- **Tamagochi**: redraws only the rectangle that changes. `scene_diff()` compares the new scene with the one on screen and invalidates only the different area, without `lv_image_set_src()`, which would invalidate the whole image. It does so only between two consecutive scene frames; after a minigame or a missed hook it redraws everything.
- **Measurements on the board** (diagnostic build, 3 minutes of use):
  - **Touch**: with a finger down it is read about every 15 ms; the longest gap is 20–45 ms. In the Maze it reaches about 100 ms.
  - **Tamagochi**: on average 8–9% of the scene per frame, 23% at the most animated moments.
  - **Watch face**: when idle it redraws nothing between one minute and the next.
  - **Slow**: the first Tamagochi draw on opening (400 ms) and the Maze in Adventure mode, which redrew the whole screen at about 9 frames per second (75 ms per frame). Adventure now uses a single image (`adventure_paint()`); the new speed is not yet measured.
- **Measurements of 2026-12-05 evening** (automatic `tour_task` round, diagnostic build): idle watch face and Apps redraw nothing; swiping between watch face and Apps takes on average 5 ms per update (max 34 ms); Timer, Meteo and Galleria stay under 3 ms; the first Tamagochi open is still slow (max 490 ms). The microSD mounts in 41–48 ms at boot.
- **Internal RAM and Wi‑Fi**: with the card mounted Wi‑Fi did not start ("malloc buffer fail"): its 16 static receive buffers (1.6 KB each) must be in internal RAM. Now there are 8 (`CONFIG_ESP_WIFI_STATIC_RX_BUFFER_NUM=8`, BA window 6): before Wi‑Fi 81 KB remain free (largest block 36 KB) and at least 19 KB while connecting. Transmit buffers are already in PSRAM.
- **Diagnostic build**: set `CONFIG_LV_USE_SYSMON`, `CONFIG_LV_USE_PERF_MONITOR` and `CONFIG_LV_USE_PERF_MONITOR_LOG_MODE` to `y` in `sdkconfig` only, not in the defaults. The log prints frames per second, draw and flush times, touch reads (`pet_app: touch:`) and the redrawn part of the scene (`pet_ui: scene:`).
- **Size**: with the Meteo app the network code is really linked, about 330 KB more. To stay under the 1.5 MiB `factory` partition (`0x180000`), WPA2-Enterprise and IPv6 are removed. TLS is client only, the certificates are the common bundle (Open-Meteo and Nominatim use Let's Encrypt) and assertions carry no text. After Studio and Galleria (web server, FAT, SDMMC, +75 KB) and the switch to Cantarell the image was 1.45 MiB with 54 KB free; with the default wallpaper moved to the microSD and the languages added it is now 1.43 MiB with **75 KB free (5%)**. The margin is tight: every new feature must be weighed. **An image that is too large only produces a warning** ("app partitions are too small"), and then the board does not boot: after every build check the "binary size … free" line.

## First install on the board (2026-12-05)

- **Board**: ESP32-S3 (QFN56) rev 0.2, 8 MB PSRAM, 32 MB flash. It had no battery and was powered from the PC.
- **Copy of the original flash**: `backups/flash-originale-<MAC>-20261205.bin` (32 MB, outside the repository: it holds board data). It contained the Waveshare factory firmware with a different partition table (`model` 952K, `factory` 9M, `ota_0`/`ota_1` 6M, `storage` 6M). To restore it:

  ```bash
  esptool.py --chip esp32s3 -p /dev/ttyACM0 write_flash 0 backups/flash-originale-<MAC>-20261205.bin
  ```

- **Flash**: `idf.py -p /dev/ttyACM0 flash` into `factory`. Clean boot: the project's partition table, game loaded from NVS, SH8601 display initialised, `Ready (standalone)`. The only warning is about the I²C pull-up resistors, printed by the driver at boot.
- **RTC**: at boot it read 10:53:11 while the PC was at 10:26 UTC and 11:26 local, so the time shown was wrong. *Sync* in the Meteo app fixes it.
- **Watch face and Meteo app** (same day): clean boot, wallpaper decoded (`face: wallpaper 410x502`), sync tested later with a real network.

## Next steps

1. **Long battery tests**: restart with the pet critical, screen off and on again after 12 hours, flat RTC, Timer alarm with the screen off.
2. **Performance**: the first Tamagochi open (about 490 ms) is the only slow spot left.
3. **Watch face**: the date.
4. **microSD packs** (phase 3): before changing the save format again, add the character ID.
5. **Flash**: 75 KB remain free in the `factory` partition. Every new feature must be weighed; the biggest reserve is the 26 px font.
