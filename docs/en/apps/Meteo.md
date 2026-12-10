# Meteo: manual weather and clock sync

A watch app to update the watch face's weather and the clock by hand, and to choose the Wi‑Fi network and the location. Part of the "Time and weather" phase of the [project](../../../Project.md). Code: `firmware/components/pet_app/pet_ui_sync.c` (screens) and `pet_weather.c` (network); technical details in [FORK.md](../../../firmware/FORK.md).

## Features

| Feature | Behaviour |
| --- | --- |
| **Main screen** | Shows the Wi‑Fi network, the postcode (CAP) with the town found, and the time of the last sync. Below are the *Sync*, *Wi‑Fi* and *Postcode* buttons and a line with progress or result. |
| **Sync** | Joins the Wi‑Fi. If the postcode is new it looks it up on OpenStreetMap, then downloads the weather from Open-Meteo and sets the clock, daylight saving included. Then it turns the radio off. |
| **Wi‑Fi** | Scans nearby networks and lists them strongest first, as "strong", "medium", "weak" or "open". A protected network opens the password keyboard, with *Show*/*Hide*. OK saves and syncs at once, so the password is tested. |
| **Postcode** | Number pad for the 5-digit Italian postcode. The town is looked up at the next sync and saved. |
| **Buttons** | BOOT syncs. PWR goes back one screen, then to Apps. |
| **Errors** | "First choose the Wi-Fi network", "First set the postcode", "Network not found", "Wrong password?", "Postcode not found", "Weather unavailable, try again". |

## Choices

- **No automatic updates**: Wi‑Fi turns on only when *Sync* is pressed or networks are scanned (decision of 2026-12-05).
- **Location from the Italian postcode**: Open-Meteo cannot search by postcode, so the lookup goes through OpenStreetMap Nominatim, one request per postcode change.
- **Data stored** on the watch (NVS): network, password, postcode, town, coordinates and last weather. The password is stored in clear text, because NVS is not encrypted.
- **Data sent**: the postcode to OpenStreetMap, the coordinates to Open-Meteo. Nothing else.
- **Attribution**: weather data by [Open-Meteo](https://open-meteo.com) (CC BY 4.0); postcode lookup by [OpenStreetMap Nominatim](https://nominatim.org), © OpenStreetMap contributors (ODbL). The app and the watch face show the attribution.

## Status on 2026-12-05

- **Checked in the simulator** with `tools/uisim/scripts/meteo.txt`: every screen, wrong password, short postcode, successful sync and updated watch face.
- **Installed and tested on the board** with a real network.
- **Languages**: texts are translated by the files on the microSD (see [sdcard/README.md](../../../firmware/sdcard/README.md)): Italian, English, Spanish, German and Japanese.

## Ideas

- Date on the watch face.
- Forecast for the next hours on the main screen.
