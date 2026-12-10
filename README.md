# esp32-watch

Firmware for the **Waveshare ESP32-S3-Touch-AMOLED-2.06** smartwatch (ESP32-S3, 410×502 AMOLED, touch, microSD): a watch face with time, weather, battery and a photo, plus six apps. It started as a fork of [ESP32Watch-Pet](https://github.com/Sethyrus/ESP32Watch-Pet) by Sethyrus. ESP-IDF 5.5.4, LVGL 9.3, Cantarell font.

| App | What it does |
| --- | --- |
| [Tamagochi](docs/en/apps/Tamagochi.md) | Offline virtual pet with life cycle, minigames, accessories and diary. From [ESP32Watch-Pet](https://github.com/Sethyrus/ESP32Watch-Pet). |
| [Labirinto (Maze)](docs/en/apps/Maze.md) | Tilt maze (motion sensor), Normal and Adventure modes. From [ESP32Watch-Maze](https://github.com/Sethyrus/ESP32Watch-Maze). |
| [Timer](docs/en/apps/Timer.md) | Pomodoro and quick timers that keep running outside the app, with an alarm. |
| [Meteo](docs/en/apps/Meteo.md) | Manual weather (Open-Meteo) and clock sync; Wi‑Fi and postcode chosen on the watch. |
| [Studio](docs/en/apps/Studio.md) | Hosts [Paty's Image-o-Matic](https://github.com/Strae/patys-image-o-matic): create an image on the phone and save it on the watch. |
| [Galleria](docs/en/apps/Galleria.md) | Chooses the watch-face wallpaper among the microSD images. |

The UI is translated into Italian, English, Spanish, German and Japanese with files on the microSD; the language is chosen with the button at the top right of *Apps*.

## Build and install

You need ESP-IDF 5.5.4 ([Espressif guide](https://docs.espressif.com/projects/esp-idf/en/v5.5.4/esp32s3/get-started/)) and a USB-C data cable.

```bash
. ~/esp/esp-idf/export.sh          # wherever ESP-IDF is installed
cd firmware
idf.py set-target esp32s3          # first time only
idf.py build                       # check the "binary size ... free" line: space must remain
idf.py -p /dev/ttyACM0 flash       # writes the factory partition
```

An image larger than the `factory` partition (1.5 MiB) only produces a warning, and then the board does not boot. Before the first install, save the original flash with `esptool.py read_flash` (it holds board data: do not publish it).

## microSD

FAT32, never formatted by the watch. Contents and instructions in [firmware/sdcard/README.md](firmware/sdcard/README.md): languages (`/lang`), default wallpaper (`/sfondo.jpg`), Studio (`/www`); Studio images go to `/upload`. [tools/sdwriter](firmware/tools/sdwriter/README.md) copies them without taking the card out of the watch. Without a card the watch works with a dark watch face and the source texts.

## Try it without the watch

```bash
cd firmware
make -C tests test                 # Tamagochi engine and minigames
make -C tools/uisim shots          # the real UI on the PC, screenshots in tools/uisim/out/
UISIM_LANG=en tools/uisim/build/uisim script tools/uisim/scripts/media.txt /tmp/out   # in another language
python3 tools/i18n/check.py sdcard/lang/*.json   # check the translations
```

## Documents

| Document | Contents |
| --- | --- |
| [Project.md](Project.md) | Plan, status and decisions. |
| [docs/en/apps/](docs/en/apps/) | One page per app. |
| [firmware/FORK.md](firmware/FORK.md) | Differences from the original fork, architecture, performance, image size, languages. |
| [hardware/](hardware/README.md) | Board specifications and pins, notes on the real board, link to the board photos. |
| [firmware/README.md](firmware/README.md), [firmware/docs/](firmware/docs/) | Original ESP32Watch-Pet and ESP32Watch-Maze documents (Spanish originals with English translations). |
| [CREDITS.md](CREDITS.md) | Original projects, libraries, fonts, data and images, with their licences. |
| [AI.md](AI.md) | How AI models were used to build and test the project. |

## Licences

- Code: MIT ([LICENSE](LICENSE)), as ESP32Watch-Pet (its original notice in [firmware/LICENSE](firmware/LICENSE)); the Maze comes from ESP32Watch-Maze, MIT ([firmware/docs/maze/LICENSE](firmware/docs/maze/LICENSE)).
- Fonts: Cantarell and the Font Awesome 5 Free symbols, SIL OFL 1.1 ([fonts/README.md](firmware/components/pet_app/fonts/README.md)); Japanese characters from Droid Sans Fallback, Apache 2.0 ([FONTS.md](firmware/sdcard/lang/FONTS.md)).
- Weather data: [Open-Meteo](https://open-meteo.com) (CC BY 4.0); postcode lookup: [OpenStreetMap Nominatim](https://nominatim.org) (© OpenStreetMap contributors, ODbL). The attribution is shown in the Meteo app and on the watch face.
- Full list in [CREDITS.md](CREDITS.md).
