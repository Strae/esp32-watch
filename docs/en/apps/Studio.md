# Studio: images from the phone to the watch

A watch app that acts as a "frame" for [Paty's Image-o-Matic](https://github.com/Strae/patys-image-o-matic). While it is open, the watch joins the Wi‑Fi and hosts the Studio, which opens from a phone or PC. There an image is edited or generated, and **Send to frame** saves it on the watch's microSD, ready for the [Galleria](Galleria.md). Part of the "Custom wallpaper" phase of the [project](../../../Project.md). Code: `firmware/components/pet_app/pet_ui_studio.c` (screen), `pet_media.c` (microSD and web server) and `pet_weather.c` (network job `NET_SERVE`).

## Features

| Feature | Behaviour |
| --- | --- |
| **Opening** | Joins the Wi‑Fi network chosen in the [Meteo](Meteo.md) app and starts the web server. The screen shows the status and the address to open, for example `http://192.168.1.23`. |
| **Studio** | From a phone or PC on the same network, the address opens Paty's Image-o-Matic from the microSD's `/www` folder. The Studio recognises the watch (`/api/state` answers `"still": true`) and **Send to frame** sends a 410×502 JPEG instead of a GIF. |
| **Saving** | Each image goes to `/sdcard/upload/` with the name chosen in the Studio (`-2`, `-3`… if it already exists). The screen counts the images received and shows the last one. |
| **No Studio on the card** | Without `/www`, the address opens a simple page built into the firmware: choose a photo, the browser crops it to 410×502 and sends it as JPEG. |
| **Galleria** | The purple button opens the Galleria (and stops the server). |
| **Closing** | PWR returns to Apps: server and Wi‑Fi turn off. After 10 minutes without requests the server stops by itself; "Restart server" starts it again. |
| **Errors** | "First choose the Wi‑Fi in the Meteo app", "Wrong password?", "Network not found", "Wi‑Fi lost, reconnecting...", "Off: 10 minutes unused". In the Studio: no card, Galleria full (32 images), file not a JPEG or larger than 3 MB. |

## Preparing the microSD

1. FAT32 card. The watch never formats it: if it does not mount, it is left as it is and the app says so.
2. Clone [Paty's Image-o-Matic](https://github.com/Strae/patys-image-o-matic) (Node.js 24), run `npm ci` and, in its folder:

   ```bash
   npm run pack:sd -- watch --skip-images --out dist-sd-watch
   ```

3. Copy `dist-sd-watch/www` to the card's root as `/www`, the `firmware/sdcard/lang` folder as `/lang` (the languages), and `firmware/components/pet_app/wallpapers/sfondo.jpg` as `/sfondo.jpg` (the default watch-face wallpaper, a pixel-art sunset). The watch creates the `/upload` folder.

[tools/sdwriter](../../../firmware/tools/sdwriter/README.md) does the same over the USB cable, without taking the card out of the watch.

## Choices for smoothness

- **Wi‑Fi on only while the app is open**, and the screen stays on while the server runs, so the watch does not sleep in the middle of an upload. With the app closed there is no cost.
- **Low-priority server** (2, below LVGL and `ui_task` at 4 and `radio_task` at 3): an upload does not slow the UI. The file goes through a 4 KB buffer and is never held whole in RAM.
- **Wi‑Fi power saving off** while the server runs, to receive at full speed.
- **Still images only** (JPEG): no animated GIFs on the watch, to keep the processor free.

## Security

While the app is open the server answers anyone on the same Wi‑Fi network, with no password, like the PIM frame. It can only read files in `/www` and write JPEGs to `/upload`; it does not list or delete files. Requests from other sites (CORS) are refused.

## Status on 2026-12-05

- **Checked in the simulator** with `tools/uisim/scripts/media.txt`: connection, address, warning without `/www`, counter of received images.
- **Installed and tested on the board.** The first test showed that with the microSD mounted Wi‑Fi found no internal RAM for its buffers: it now uses 8 instead of 16 and starts with 81 KB free (see [hardware/Notes.md](../../../hardware/Notes.md), "Internal RAM and Wi‑Fi"). While the server runs the UI redraws nothing extra (updates under 1 ms).
- **Languages**: texts are translated by the files on the microSD (see [sdcard/README.md](../../../firmware/sdcard/README.md)): Italian, English, Spanish, German and Japanese.
