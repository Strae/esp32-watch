# Contents of the watch's microSD

Copy this folder's contents to the root of a FAT32 microSD, plus the Studio and the wallpaper: with a card reader, or over the USB cable without taking the card out of the watch with [tools/sdwriter](../tools/sdwriter/README.md). The watch never formats the card. Without a card everything works, with a dark watch face, the source texts, and no Studio or Galleria.

| On the card | From | Purpose |
| --- | --- | --- |
| `/lang/*.json`, `/lang/config.json` | this folder (`lang/`) | UI translations: `it`, `en`, `es`, `de`, `ja`. `config.json` sets the default language (`"default": "it"`). |
| `/lang/ja_s.bin`, `ja_m.bin`, `ja_l.bin` | this folder | The Japanese characters Cantarell lacks (274 glyphs, 151 KB in all), read only with Japanese. |
| `/sfondo.jpg` | `components/pet_app/wallpapers/sfondo.jpg` | The default watch-face wallpaper (baseline JPEG, 410×502). |
| `/www/` | [Paty's Image-o-Matic](https://github.com/Strae/patys-image-o-matic): `npm run pack:sd -- watch --skip-images --out dist-sd-watch`, then `dist-sd-watch/www` | The Studio, served by the Studio app. |
| `/upload/` | created by the watch | Images sent from the Studio, chosen with the Galleria. |

## Languages

- **Choosing the language**: on the watch, the button with the language code at the top right of *Apps* lists the languages in the `lang` folder. The choice is saved and the watch restarts (about 2 seconds) to rebuild the screens. *Original text* shows the texts as written in the code: Spanish for Tamagochi and Labirinto, Italian for the rest.
- **Without a choice** `config.json` applies. Without files, or for a missing line, the original text appears.
- **Format**: `{"name": "English", "font": "", "strings": {"Comer": "Eat", …}}`. The key is the text as written in the code. Translations that change the key's `%d`/`%s` are ignored, so a wrong file cannot crash the watch.
- **Adding or fixing**: edit `tools/i18n/translations.py` (one row per text), then:

  ```bash
  python3 tools/i18n/translations.py && python3 tools/i18n/check.py sdcard/lang/*.json
  ```

  A new language with characters outside Latin-1 needs its own fonts: see the commands in [FORK.md](../FORK.md) ("Languages").
