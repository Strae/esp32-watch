# ESP32-S3 smartwatch development plan

One firmware for the Waveshare ESP32-S3-Touch-AMOLED-2.06, with a customisable watch face, date and weather on the same screen and a virtual-pet care game. The watch face is the home screen; swiping left opens the **Apps** menu. At the end are the apps already added and those to evaluate. The quick guide (build, install, prepare the microSD) is in the [README](README.md).

## Status on 2026-12-05

The firmware builds, is installed on the board, boots in 1.5 seconds and has been tried on every app. The code is in [`firmware/`](firmware/), a fork of [ESP32Watch-Pet][pet] by Sethyrus; differences, tests and commands are in [FORK.md](firmware/FORK.md).

| Part | Status |
| --- | --- |
| Firmware base | **Done.** Fork at upstream commit `d102777`, ESP-IDF 5.5.4, reproducible build (1.43 MiB, 75 KB free in the `factory` partition), engine tests and UI simulator on the PC. The factory flash was saved before the first flash (outside the repository). |
| App menu | **Done.** *Apps* is a two-row icon grid with Tamagochi, Labirinto, Timer, Meteo, Studio and Galleria, to the right of the watch face: swipe to move. PWR returns to Apps from every app and to the watch face from Apps. |
| [Tamagochi](docs/en/apps/Tamagochi.md) | **Life cycle done.** Health, critical state, death, diary, new egg, grace after absences and v5 save with migration. Tried on the board. microSD packs still missing. |
| [Labirinto](docs/en/apps/Maze.md) | **Integrated.** [ESP32Watch-Maze][maze] hosted by the Apps menu. To try on the board: motion-sensor calibration and a full game. |
| [Timer](docs/en/apps/Timer.md) | **Done.** Pomodoro 25/5/15 and quick timers, in the background, with an alarm that turns the screen on. The alarm now sounds even with the Tamagochi's volume at zero. |
| [Meteo](docs/en/apps/Meteo.md) | **Installed.** Manual weather and clock sync, Wi‑Fi network choice with password, and postcode. Tried on the board with a real network. |
| [Studio](docs/en/apps/Studio.md) | **Installed.** With the app open the watch joins the Wi‑Fi and hosts Paty's Image-o-Matic from the microSD; *Send to frame* saves a 410×502 JPEG in `/upload`. |
| [Galleria](docs/en/apps/Galleria.md) | **Installed.** List of the microSD images, preview, *Use as wallpaper* and *Delete*. |
| Font | **One only**: Cantarell (the same as the Studio), antialiased, with accented letters. It replaces the Jersey pixel fonts and Montserrat (decision of 2026-12-05). |
| Languages | **Installed.** The whole UI is translated with files on the microSD (`/lang`): Italian, English, Spanish, German and Japanese, 321 texts. Chosen with the button at the top right of *Apps*; the default is in `/lang/config.json`. See [sdcard/README.md](firmware/sdcard/README.md). |
| Performance | The Tamagochi redraws only what changes, the watch face is a single image and Wi‑Fi turns on only for Meteo and Studio: the Tamagochi's scans are off. microSD reading, image decoding and the web server run below the UI's priority. Bluetooth is not in the firmware. Touch answers in 15–45 ms. The Maze's Adventure mode now draws floor and walls as one image; before it ran at about 9 frames per second. The first Tamagochi open is still slow (about 490 ms). |
| Watch face, time and weather, wallpapers | **Installed.** Large time, battery with percentage and charging state, weather and a JPEG wallpaper read from the microSD (`/sfondo.jpg`, in the repository the pixel-art sunset; without a card the background is dark), in one image. Weather and time update only by hand, with the [Meteo](docs/en/apps/Meteo.md) app: Wi‑Fi and password chosen on the watch, location from the postcode. The wallpaper is chosen with the [Galleria](docs/en/apps/Galleria.md). The date is missing. |

## Firmware base

- Use the **fork of ESP32Watch-Pet** as the firmware base. For the first build use **ESP-IDF 5.5.4**, LVGL 9 and the Waveshare BSP in the versions pinned by the chosen upstream commit. Reproduce the build before updating dependencies. Check display, touch and OPI PSRAM on the revision in use. [ESP32Watch-Pet][pet] · [ESP32Watch-core board services][petcore] · [Components and pinout](hardware/Components.md)
- Share navigation, the time/RTC service, settings and microSD access among the apps. Store settings, last weather and the game in **NVS**. Use the FAT32 microSD for importable content and keep the base assets in the firmware. [Espressif NVS][nvs] · [Waveshare examples][examples]
- Run network and I/O outside the graphics task and send results to the UI through events. Lower the brightness and turn the panel off after inactivity. Check a reliable wake-up mode on the board before introducing deep sleep.

## 1. Customisable wallpaper

- Show solid colours, built-in images and personal files from the microSD. Start from JPEGs prepared at **410 × 502 px** and use the LVGL Tiny JPEG decoder. Show a preview of the watch face before applying the choice and offer an adjustable dark veil to keep time and weather readable. [LVGL image decoders][lvimg]
- Save the wallpaper ID in NVS. If the card is removed, the file is missing or decoding fails, show the default wallpaper. The first release uses a microSD to import new images.
- **Check**. Apply a personal wallpaper, restart and check that it stays selected. Remove the microSD with the device off and check that the watch face opens and stays readable.

## 2. Date, time and weather on one screen

- Show **large 24-hour time**, day and date, location, temperature in °C, weather icon and time of the last update. Include original icons for clear day and night, clouds, fog, rain, snow, thunderstorm and unavailable data. Use `weather_code` (WMO) and `is_day` to choose the icon. [Open-Meteo weather API][weather]
- Keep the time in UTC in the **PCF85063ATL**. At boot read the RTC and apply the local time zone for display; when Wi‑Fi is available, sync and update the RTC. Use **Europe/Rome** as the initial editable value, with daylight-saving handling. Allow manual date and time setting when RTC and network are unavailable. [Time handling in ESP-IDF][clock]
- Configure Wi‑Fi from the watch and choose the location from the **postcode** (decision of 2026-12-05, instead of search by name). Save name and coordinates, keeping the clock's time zone independent. For personal use, query **Open-Meteo** over HTTPS with `esp_http_client`, verified certificates and `cJSON`, requesting only the current data needed. **Update only by hand**, from the Meteo app (decision of 2026-12-05: no automatic updates, so Wi‑Fi is not kept on). Show the last available data with its update time, and "Weather unavailable" if the cache is empty. Include the Open-Meteo attribution in the weather information. [Location search][geo] · [Weather API][weather] · [ESP-IDF HTTP client][http] · [cJSON][json]
- **Check**. Boot without network with a valid RTC, then repeat with an RTC to be set. Try a daylight-saving change, a location change, Wi‑Fi loss and weather recovery.

## 3. Fully offline virtual pet

Fork **Sethyrus/ESP32Watch-Pet**, record the starting commit and keep the MIT licence. Build the original version, run `make -C tests test` and try the simulator before changing anything. The project uses ESP-IDF, LVGL and the official BSP for our Waveshare ESP32-S3-Touch-AMOLED-2.06. [Upstream sources and tests][pet]

- **Existing features**. Keep food, play, hygiene, sleep, evolutions tied to the three minigames, coins, accessories, the 16-form album and generations. Keep the full game available offline and make Wi‑Fi exploration optional.
- **Life cycle**. Extend the existing engine with illness, death after prolonged critical health, a memory in the diary and a restart from a new egg. Add a grace window after long absences. Check how the game computes time with the device off and use the RTC to rebuild it where needed. With an invalid or backwards RTC, hold the retroactive decay until the time is reliable again.
- **Characters and rules**. Import packs from `/sdcard/pets/` with a versioned JSON manifest, stable ID, sprites, growth stages and rules supported by the engine. Include an example pack with an original character and document how to make more.
- **Minigames**. Use the fork's three games as the base. Add a format for variants from `/sdcard/minigames/` with parameters such as duration, difficulty and rewards. A new kind of interaction needs a module in the engine and a firmware update.
- **Saves and microSD**. Keep progress in internal memory, starting from the upstream save system. Version the format and migrate existing games. If a pack is missing or the microSD is unreadable, keep the game and use fallback content in flash. Validate paths, sizes and values before loading packs.
- **Check**. Try the three minigames, complete the new life cycle, simulate absences and a wrong date, check resume after power-off and import character, variant and rule without reflashing. Repeat a session with the network off and without a microSD.

## Development and installation phases

| Phase | Result to check on the board | Status |
| --- | --- | --- |
| 1. Fork check | Upstream commit pinned, tests and simulator run, game built and tried on the board with touch, offline saves and wake-up on battery. | Almost done: build, flash and boot checked with the board on USB power. Battery run and wake-up still missing. |
| 2. Watch face and settings | Touch navigation, wallpaper choice, restored preferences and panel-off timer. | Done: watch face and Apps with swipes, wallpaper chosen with the Galleria and kept after restart, language chosen from Apps. |
| 3. Time and weather | RTC and network time sync, one screen with icons, cache and recovery after network errors. | Done in manual form: Meteo app with Wi‑Fi, postcode, RTC from the HTTP `Date` header, cache in NVS. Tried on the board. |
| 4. Pet extensions | Life cycle with death and rebirth, three upstream minigames checked and save migration. | Done on the PC and installed. The long test on the board remains. |
| 5. Packs and release | Original character, rule and minigame variant imported from microSD, memory and power checks, versioned firmware and USB reinstall test. | To start. The microSD (FAT32) already holds wallpaper, Studio and languages. |

1. Prepare a build with target `esp32s3`, 32 MB flash, OPI PSRAM and a verified BSP configuration. Keep build settings, locked dependencies and the partition table with the project.
2. Before the first install, keep the official Waveshare binary at hand for recovery. If the board has data or settings to keep, save them before replacing the firmware. [Factory firmware and recovery][factory]
3. Connect a USB-C data cable. For the standalone test, the upstream flash command writes the `factory` partition and replaces any ESP32Watch-Launcher. With that launcher already installed, follow its procedure to load Pet into its OTA slot. For the reference standalone build, run from the fork's folder: [Upstream instructions][pet]

   ```bash
   idf.py set-target esp32s3
   idf.py build
   idf.py -p PORT flash monitor
   ```

   Replace `PORT` with the detected port, for example `/dev/ttyACM0`. If the device is missing, hold **BOOT** while powering on to enter download mode. After flashing, restart in normal mode. [Waveshare install guide][idf] · [Recovery mode][factory]

4. Boot the firmware without a microSD, then try with the FAT32 card and the example packs. In later updates keep the partition table compatible, avoid erasing the whole flash and check save migration.

## Other apps

Already in the firmware:
- [Labirinto](docs/en/apps/Maze.md), from [ESP32Watch-Maze][maze].
- [Timer](docs/en/apps/Timer.md), implementing the "Pomodoro and quick timers" proposal. The countdown shows on the Apps menu.
- [Meteo](docs/en/apps/Meteo.md), to update weather and time by hand and choose Wi‑Fi network and postcode.
- [Studio](docs/en/apps/Studio.md), to create images with Paty's Image-o-Matic from the phone and save them on the microSD.
- [Galleria](docs/en/apps/Galleria.md), to choose the watch-face wallpaper among the microSD images.

To evaluate:

| App | What it does | Resources and effort |
| --- | --- | --- |
| **Daily goals** | Three habits to tick every day, with a weekly view. For example water, reading and stretching. | RTC and NVS. Low. |
| **Walk** | Counts steps during a session started by hand and shows duration and goal reached. | QMI8658C IMU. Medium, needs calibration on the wrist. |
| **Voice memos** | Records an idea with one tap, saves the file with date and time and plays it back on the watch. | Microphones, speaker and microSD. Medium. |
| **Presentation remote** | Moves slides forward or back from the wrist over Bluetooth. | BLE HID and pairing tests with the computer. Medium. |

[idf]: https://docs.waveshare.com/ESP32-S3-Touch-AMOLED-2.06/ESP-IDF
[examples]: https://github.com/waveshareteam/ESP32-S3-Touch-AMOLED-2.06
[factory]: https://docs.waveshare.com/ESP32-S3-Touch-AMOLED-2.06/Instructions-For-Use
[nvs]: https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/api-reference/storage/nvs_flash.html
[lvimg]: https://lvgl.io/docs/open/9.5/main-modules/images/decoders.html
[weather]: https://open-meteo.com/en/docs
[geo]: https://open-meteo.com/en/docs/geocoding-api
[clock]: https://docs.espressif.com/projects/esp-idf/en/v5.5.5/esp32s3/api-reference/system/system_time.html
[http]: https://docs.espressif.com/projects/esp-idf/en/v5.5.5/esp32s3/api-reference/protocols/esp_http_client.html
[json]: https://components.espressif.com/components/espressif/cjson
[pet]: https://github.com/Sethyrus/ESP32Watch-Pet
[maze]: https://github.com/Sethyrus/ESP32Watch-Maze
[petcore]: https://github.com/Sethyrus/ESP32Watch-core
