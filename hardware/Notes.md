# Notes on the real board

What we checked with this project's firmware (2026-12-05). The official specifications are in [Components.md](Components.md); firmware details in [FORK.md](../firmware/FORK.md).

## Unit used

| Item | Value |
| --- | --- |
| SoC | ESP32-S3 (QFN56) revision 0.2 |
| Memory | 8 MB octal PSRAM, 32 MB flash |
| Factory firmware | Waveshare demo with a different partition table (`factory` 9 MB, two 6 MB `ota`, 6 MB `storage`). Before the first flash, save the whole flash with `esptool.py read_flash`: the copy holds board data and must not be published. |
| USB port | `/dev/ttyACM0` on Linux (native USB Serial/JTAG). If it does not appear, hold BOOT while powering on. |

## Partitions

The firmware uses the shared table of ESP32Watch-Launcher ([partitions.csv](../firmware/partitions.csv)): 1.5 MiB `factory` at `0x20000`, seven 2 MiB `ota` slots and a 16 MB FAT `storage`. `idf.py flash` writes `factory`. **An image larger than `factory` only produces a warning**, and then the board does not boot: after every build check the "binary size … free" line.

## Buttons and power

- **PWR** is not a GPIO: it goes to the AXP2101's `PWRON`. The firmware reads a short press (back); holding it for about 6 s turns the board off. Powered only by USB, without a battery, it may stay on.
- **BOOT** (GPIO0, active low) is the apps' main button.
- Do not write the AXP2101's power or protection registers (ESP32Watch-core rule, `docs/PMU_SAFETY.md`).
- No vibration motor: GPIO18 does nothing.

## Display and touch

- The wiki names the CO5300 controller; the BSP uses the `esp_lcd_sh8601` driver, which works: the BSP is authoritative. Display and touch start with ESP32Watch-core's `watch_display_start()`, never with `bsp_display_start()`.
- Touch is read about every 15 ms with a finger down; the longest gaps measured are 20–45 ms.

## microSD

- 1-bit SDMMC: CLK GPIO2, CMD GPIO1, D0 GPIO3 (GPIO17 appears only in the Arduino SPI examples). It mounts in 41–48 ms.
- The BSP warns "Long filenames on SD card are disabled": a false alarm, long names work (`CONFIG_FATFS_LFN_HEAP`).
- To write to it without taking the card out of the watch: [tools/sdwriter](../firmware/tools/sdwriter/README.md).

## Internal RAM and Wi‑Fi

Internal RAM (512 KB, shared with Wi‑Fi) is the tightest resource; everything that can goes to PSRAM. With the microSD mounted and 16 static receive buffers Wi‑Fi did not start ("malloc buffer fail"): with 8 buffers 81 KB remain free before Wi‑Fi and at least 19 KB while connecting.
