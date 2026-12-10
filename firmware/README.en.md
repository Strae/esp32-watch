> **English translation** of the original ESP32Watch-Pet README ([README.md](README.md), in Spanish), by Sethyrus, MIT licence: <https://github.com/Sethyrus/ESP32Watch-Pet>. It describes the upstream game as of 2026-10-18; this fork's changes are in [FORK.md](FORK.md).

# ESP32Watch-Pet

Tamagotchi-style virtual pet for the Waveshare **ESP32-S3-Touch-AMOLED-2.06** with `ESP-IDF 5.5.4` + `LVGL 9` + the official Waveshare BSP.

Status: **game v2** (2026-10-18). Four needs, each with its action (eat, play, clean, sleep), three minigames that train the adult's branch, coins, wishes, level, accessories, a 16-form album and generations. Wi‑Fi is optional exploration: new signals give coins, treats and gifts. It never dies.

| Document | Contents |
| --- | --- |
| [docs/PET_DESIGN.md](docs/PET_DESIGN.md) ([EN](docs/PET_DESIGN.en.md)) | Product: mechanics, stats, evolution, acceptance criteria |
| [docs/PET_TECH.md](docs/PET_TECH.md) ([EN](docs/PET_TECH.en.md)) | Architecture, rendering, radio, persistence, power measurement |
| [docs/STYLEGUIDE.md](docs/STYLEGUIDE.md) ([EN](docs/STYLEGUIDE.en.md)) | Style guide for the code-generated art |
| [docs/RESEARCH.md](docs/RESEARCH.md) ([EN](docs/RESEARCH.en.md)) | Analysis of references and asset sources |
| [docs/DECISIONS.md](docs/DECISIONS.md) ([EN](docs/DECISIONS.en.md)) | Decisions taken and pending |
| [docs/CAPABILITY-MAP.md](docs/CAPABILITY-MAP.md) ([EN](docs/CAPABILITY-MAP.en.md)) | Modules and phases |

It can be installed as an app next to the others (OTA slot) or as the watch's only firmware (standalone); see `PET_TECH.md`.

## Try it without the watch

```sh
make -C tests test          # engine, player bots (weeks in seconds) and minigames
make -C tools/uisim shots   # the real interface on the PC: PNG screenshots in tools/uisim/out/
make -C tools/uisim run     # interactive window (mouse = finger, b = BOOT, p = PWR)
```

## Build and flash

```sh
source "$HOME/.espressif/tools/activate_idf_v5.5.4.sh"   # EIM; other installs: core docs/SETUP.md
idf.py set-target esp32s3
idf.py build
idf.py -p <PORT> flash monitor   # e.g. /dev/tty.usbmodem1101; without -p it auto-detects
```

To flash it inside the launcher, use ESP32Watch-Launcher's `flash_all.sh` (it is in its `apps.conf`: `pet ota_5`; `ota_4` is core's test slot). On its own, `idf.py flash` writes it to `factory` and replaces the Launcher.

## Documentation

Hardware and environment documentation is in [ESP32Watch-core/docs](https://github.com/Sethyrus/ESP32Watch-core/tree/main/docs): hardware and pins, ESP-IDF setup, gotchas, architecture and bring-up.

## Licence

MIT. See [LICENSE](LICENSE).
