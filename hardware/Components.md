# Waveshare ESP32-S3-Touch-AMOLED-2.06

Development board in smartwatch form, with case and removable strap. The base model (SKU 31957) includes the battery. The `ESP32-S3-Touch-AMOLED-2.06-EN` variant (SKU 31958) is sold without battery. [Waveshare documentation][wiki] · [Product page][store]

Annotated photo of the board: on the [Waveshare documentation](https://docs.waveshare.com/ESP32-S3-Touch-AMOLED-2.06) (© Waveshare).

## Processor, memory and connectivity

| Item | Specification |
| --- | --- |
| SoC | ESP32-S3R8, 32-bit dual-core Xtensa LX7, up to 240 MHz |
| Internal memory | 512 KB SRAM, 384 KB ROM |
| Extra memory | 8 MB octal PSRAM (OPI), 32 MB external flash |
| Radio | 2.4 GHz Wi‑Fi (802.11 b/g/n), Bluetooth 5 LE, on-board antenna |
| USB-C | 5 V power, charging, programming and debugging through the native USB |

For Wi‑Fi compatibility the SoC datasheet is authoritative. [Product page][store] · [Espressif datasheet][soc]

## Components and pinout

Numbers in the table are ESP32-S3 GPIOs. All on-board I²C devices share **SCL 14 and SDA 15**.

| Peripheral | Component and bus | GPIOs and signals |
| --- | --- | --- |
| 2.06″ AMOLED display | CO5300, dedicated QSPI | SIO0–SIO3 on IO 4–7, CLK 11, CS 12, reset 8, TE 13 |
| Capacitive touch | FT3168 in the configuration described by the wiki, I²C | INT 38, reset 9 |
| Power management and charging | AXP2101, I²C | Shared bus, 7-bit I²C address `0x34` |
| Motion | QMI8658C, three-axis accelerometer and gyroscope, I²C | INT1 21 |
| Real-time clock | PCF85063ATL, I²C | INT 39 |
| Audio playback | ES8311 codec, I²C control and I²S data | ESP32 TX on 40, shared I²S clocks |
| Audio capture | ES7210, ADC for two microphones, I²C control and I²S data | ESP32 RX on 42, shared I²S clocks |
| I²S clocks | Shared between playback and capture | MCLK 16, BCLK 41, LRCK/WS 45 |
| Speaker | NS4150B amplifier | Active-high enable on 46 (`PA_CTRL`) |
| microSD (TF) slot | SPI or 1-bit SDMMC | SPI with MOSI 1, SCK 2, MISO 3 and CS 17. 1-bit SDMMC with CMD 1, CLK 2 and D0 3 |
| Native USB | USB-C and reserved pads | D− 19, D+ 20 |
| UART0 | Debug pads | TX 43, RX 44 |
| BOOT button | Active-low input and boot strapping pin | 0 |
| PWR button | Power on and off, state while on | 10 (`SYS_OUT`), high when pressed |

The I²C pads expose the bus already used by the internal peripherals. To add devices, check addresses and logic levels. Power pads are `VBUS`, `VCC3V3` and `GND`. Waveshare gives 50 mA as the limit for an external load on the 3.3 V pad. Keep GPIO0 for the BOOT function and keep the USB and UART GPIOs free if they are needed for programming and logs. [Waveshare pinout][pinout] · [ESP-IDF guide][idf] · [Arduino examples][arduino] · [Waveshare FAQ][faq]

## Display and touch interface

- The panel has a resolution of **410 × 502 px**, 16.7 million colours declared and a maximum brightness of **600 cd/m²**. The CO5300 sets brightness with the QSPI command `0x51`, with values from `0x00` to `0xFF`. The TE signal on GPIO13 synchronises panel updates. [Product page][store] · [Waveshare pinout][pinout] · [Waveshare FAQ][faq]
- A full-screen RGB565 framebuffer needs **411,640 bytes** (about 402 KiB). Two full buffers need about 804 KiB. To size the LVGL buffers, consider the PSRAM and check the transfer driver's memory requirements. Keep screen rotation and touch coordinate transformation consistent. [Arduino guide][arduino] · [ESP-IDF guide][idf]
- For touch, the wiki and the Arduino examples describe the FT3168. From version 2.0.1 the official BSP also documents automatic detection of the CST820B (`0x15`) or the FT6146 (`0x38`). If touch does not respond, check the board's controller and the driver version used by the project. [Waveshare documentation][wiki] · [ESP Component Registry][bsp]

## Power and button behaviour

- The AXP2101 PMIC manages the power rails and charges the **3.7 V** lithium battery through an **MX1.25** connector. With the battery connected, the RTC can keep the time while the board is off. [Waveshare documentation][wiki]
- **PWR** turns the board on with a short press and off after about **6 seconds** of continuous press. USB-C charging stays available with the device off. To use PWR as an input in the app, mind the power-off threshold. [Waveshare documentation][wiki]
- **BOOT** can be read by the firmware while the board is on. For USB recovery, hold it while powering on to enter download mode. After flashing, power the board off and on. [Factory firmware instructions][factory] · [Waveshare FAQ][faq]
- Waveshare gives a **400 mAh** battery, **4 × 27 × 28 mm**. The battery life figures are indicative: about 1 hour at full brightness, 3–4 hours with the display off and about 6 hours in the low-power scenario. Measure battery life on the final firmware with display, radio and sensors active according to the app's profile. [Waveshare FAQ][faq]

## References for firmware development

| Environment or function | Starting point |
| --- | --- |
| ESP-IDF | Target `esp32s3` and BSP `waveshare/esp32_s3_touch_amoled_2_06`. Follow the versions and configuration of the chosen example. |
| Arduino IDE | `ESP32S3 Dev Module` board, 32 MB flash, `OPI PSRAM` and `USB CDC On Boot` enabled. LVGL needs an app partition sized for the graphics assets. |
| Interface and touch | `02_lvgl_demo_v9` on ESP-IDF to initialise display and touch. `03_esp-brookesia` shows a launcher with status bar and app management. |
| Sensors and power | `04_Immersive_block` on ESP-IDF for accelerometer reading and calibration. `01_AXP2101` to check communication with the PMIC. |
| Storage and media | `07_LVGL_SD_Test` on Arduino mounts a microSD in 1-bit SDMMC mode on `/sdcard`. Waveshare uses FAT32 for the first test. On ESP-IDF, `06_videoplayer` shows how to read video and audio from the card. |
| Microphones and audio | `05_Spec_Analyzer` on ESP-IDF shows stereo microphone capture. `08_ES8311` on Arduino is a reference for the I²S pins and the speaker enable. |
| Board check | The factory firmware guide includes the official image, recovery instructions and demos to try touch, audio, IMU and microSD. |

[ESP-IDF guide][idf] · [Arduino guide][arduino] · [Official examples and sources][repo] · [Factory firmware][factory] · [Schematic, mechanical drawing and component datasheets][resources]

[wiki]: https://docs.waveshare.com/ESP32-S3-Touch-AMOLED-2.06
[pinout]: https://docs.waveshare.com/ESP32-S3-Touch-AMOLED-2.06#pinout-definition
[store]: https://www.waveshare.com/product/esp32-s3-touch-amoled-2.06.htm
[soc]: https://documentation.espressif.com/esp32_s3_datasheet_en.pdf
[faq]: https://docs.waveshare.com/ESP32-S3-Touch-AMOLED-2.06/FAQ
[idf]: https://docs.waveshare.com/ESP32-S3-Touch-AMOLED-2.06/ESP-IDF
[arduino]: https://docs.waveshare.com/ESP32-S3-Touch-AMOLED-2.06/Arduino
[bsp]: https://components.espressif.com/components/waveshare/esp32_s3_touch_amoled_2_06/versions/2.0.1/readme
[factory]: https://docs.waveshare.com/ESP32-S3-Touch-AMOLED-2.06/Instructions-For-Use
[repo]: https://github.com/waveshareteam/ESP32-S3-Touch-AMOLED-2.06
[resources]: https://docs.waveshare.com/ESP32-S3-Touch-AMOLED-2.06/Resources-And-Documents
