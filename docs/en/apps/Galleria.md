# Galleria: watch-face wallpaper from the microSD

A watch app to choose the watch-face wallpaper among the images saved with the [Studio](Studio.md), and to delete those no longer needed. It implements the wallpaper choice planned in the "Custom wallpaper" phase of the [project](../../../Project.md). Code: `firmware/components/pet_app/pet_ui_gallery.c` (screens) and `pet_media.c` (microSD, decoding).

## Features

| Feature | Behaviour |
| --- | --- |
| **List** | "Default wallpaper" (`/sfondo.jpg` in the microSD's root; without that file, a plain dark background) and the JPEGs in `/sdcard/upload/`, newest first, up to 32. The wallpaper in use is highlighted and marked with `*`. |
| **Preview** | Tapping an image shows it full screen as it will look behind the time, with the watch face's dark veil. |
| **Use as wallpaper** | The watch face changes at once; the choice survives a restart. |
| **Delete** | Two taps: the first asks "Sure?", the second deletes the file from the microSD. If it was the wallpaper in use, the default comes back. The default wallpaper cannot be deleted. |
| **Buttons** | `<` or PWR return to the list; PWR on the list returns to Apps. |
| **Errors** | "Insert a microSD", "No images: upload them with the Studio app", "Image not readable (a JPEG is needed)". |

## Choices for smoothness

- **Reading and decoding off the UI**: they run in the `media` task at priority 2. The list keeps scrolling and the preview appears when ready; the LVGL lock is taken only for the final wallpaper swap.
- **One decode only**: "Use as wallpaper" copies the already decoded preview (a few milliseconds) instead of reading the file again.
- **Large photos**: a photo larger than the screen is scaled down by an integer factor while decoding and cropped to the centre. Over 24 megapixels or 3 MB it is refused. Studio images (410×502, about 60 KB) decode in a few tens of milliseconds.
- **Memory**: wallpaper and preview are two 400 KB RGB565 images in PSRAM. The preview stays allocated after first use, to avoid fragmenting memory.
- **Boot**: at start-up the card is mounted and the wallpaper read and decoded before the watch face appears. If the chosen file is missing or damaged, `/sfondo.jpg` is used; without a card the watch face is plain dark. The default wallpaper is no longer in the firmware, to free 31 KB of flash (decision of 2026-12-05).

## Stored data

The chosen file name is in NVS (namespace `watch`, key `wall`); without the key the default wallpaper applies.

## Status on 2026-12-05

- **Checked in the simulator** with `tools/uisim/scripts/media.txt`: list, preview, wallpaper change on the watch face, confirmation and deletion.
- **Installed and tested on the board.** The microSD mounts in 41–48 ms; at boot the wallpaper from the card adds about 0.2 s (ready in 1.5 s). Without a card the watch face is dark.
- **Languages**: texts are translated by the files on the microSD (see [sdcard/README.md](../../../firmware/sdcard/README.md)): Italian, English, Spanish, German and Japanese.
