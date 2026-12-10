> **English translation** of [RESEARCH.md](RESEARCH.md), from the original ESP32Watch-Pet project by Sethyrus (MIT, <https://github.com/Sethyrus/ESP32Watch-Pet>). It is upstream's analysis of references, as of 2026-10-17; licences and figures are as found then.

# Research: references for the pet

Analysis of the brief's references and other sources, done on 2026-10-17 by reading code and READMEs directly (GitHub API and raw files). Everything below is **design material**: no GPL code or third-party art is copied. Numbers come from the source code unless stated otherwise.

Status of the conclusions: `PET_DESIGN.md` (mechanics), `PET_TECH.md` (architecture) and `STYLEGUIDE.md` (art) come from here.

## 0. Corrections to the original brief

| Brief item | Reality |
| --- | --- |
| RoboEyes "idea, no code" | Correct in practice, but it is **GPL-3.0** (header and `LICENSE.txt`). Ideas only. |
| pocket-tank as a "pet" reference | It is an **aquarium**: a 14.3 M-parameter LLM picks 1 of 8 goals per fish and a reflex layer moves it. **There is no food via Wi‑Fi** (Wi‑Fi only for OTA and clock). |
| pocket-tank "already runs on this board" with the BSP | It runs on this board, but with **its own drivers** (`esp_lcd_sh8601`, FT3168 over direct I2C, no BSP), and **without LVGL on the device** (LVGL only provides the SDL window in the simulator). |
| TamaFi "evolution by stages" | The ADULT and ELDER stages are **unreachable** because of a bug (see 1). All four stages use the same sprite. |
| TamaFi, MIT code | The code is MIT. **The art cannot be redistributed** (see 1). |
| Catode32, art "not used" | Confirmed: CC BY-NC-ND 4.0 (ND forbids even scaling it). |

## 1. TamaFi (cifertech/TamaFi)

Licence: MIT code. Third-party art: Mecha-Stone Golem (itch.io) **forbids reselling and redistribution**; MyPixelWorld CC BY 4.0; a GUI pack of doubtful licence; VolosR/SpritesTuT without licence. 464 stars, Arduino sketch with TFT_eSPI (~1,170 lines in `TamaFi.ino` + `ui.cpp`). The README itself admits simplified parts.

**Stats.** `hunger` (actually satiety), `happiness`, `health`, 0–100, start 70. Traits at first boot: curiosity 40–89, activity 30–89 (unused), stress 20–79.

**Decay** (only with the device on, no offline catch-up):

| Stat | Rate | From 100 to 0 |
| --- | --- | --- |
| hunger | −2 every 5 s | ~4 min |
| happiness | −1 every 7 s (−3 if the last scan found 0 networks and it was > 30 s ago) | ~12 min |
| health | −1 every 10 s (−2 if hunger or happiness < 20) | ~17 min |

It dies when all three reach 0.

**Mood** (priority ladder, first match wins): SICK (health < 25, or 0 networks for > 60 s) → HUNGRY (hunger < 25) → EXCITED (happiness > 80 and > 8 networks) → HAPPY (happiness > 60 and ≥ 1 network) → BORED (0 networks for > 30 s) → CURIOUS (a hidden or open network) → CALM. Mood only changes the idle animation speed (120/200/280 ms per frame).

**Decision engine** (every random 8–15 s, when idle). Each option scores its "desire" and the maximum wins:
- Hunt = (100 − hunger) + curiosity/2; ×0.5 if 0 networks; +20 if HUNGRY.
- Discover = curiosity + 10·hidden + 6·open + 2·networks + rand(0–20); ×0.5 if 0 networks; +15 CURIOUS, +10 BORED/EXCITED.
- Rest = (100 − health) + stress/2; −10 if hunger < 20; +20 SICK; −10 HUNGRY.
- Idle = 10.

**From scan to food.** Each scan gives `WifiStats`: networks, strong (RSSI > −60), hidden, open, WPA, average RSSI.
- Hunt: `hunger += min(35, 2·networks + 3·strong)`; `happiness += min(30, 3·(2·hidden + open) + (avgRssi+100)/3)`; `health += 5` if avgRssi > −75, +5 if > −65, +3 if strong > 5. With 0 networks: hunger −15, happiness −10, health −5.
- Discover: `happiness += min(35, (4·hidden + 3·open + networks)/2)`, `hunger −5`.
- There is no "environment quality score": just the counters of the last scan.

**Evolution.** BABY → TEEN (≥ 20 min, average > 35) → ADULT (≥ 60 min, average > 45) → ELDER (≥ 180 min, average > 40). **Bug:** `ageMinutes` is reduced by 60 when it reaches 60 and evolution only looks at `ageMinutes`, so it never passes 59: only TEEN is reachable.

**Persistence.** `Preferences`, every 30 s (15/30/60 selectable).

**Adopted:** scan → food formulas (rescaled), desire engine, mood as a ladder, traits that bias decisions. **Dropped:** the art, the rates (a life of minutes), the scan frequency (every 8–15 s is unworkable on battery), death.

## 2. pocket-tank (mediacutlet/pocket-tank)

Licence: MIT code; the 44 PNG icons fall under that MIT. The sounds are generated with ElevenLabs and the model was trained on Gemma output: check terms before reusing sounds or model. 221 stars, created 2026-08-24, last activity 2026-10-16, v0.3.5 alpha, with autotest CI and very detailed development notes (`docs/`).

**Architecture.** `common/` (shared C core: `tank.c`, `render.c` of ~3,800 lines, `progression.c`, audio, icons), `sim/` (SDL2 simulator; LVGL 9.2.2 only for the window with an RGB565 canvas) and `firmware/` (ESP-IDF 5.4). Each hardware piece is a small replaceable file with a stub version: `display_port_sh8601.c`, `touch_port_ft3168.c`, etc. It detects the board over I2C (the RTC at 0x51 identifies the watch).

**Board data** (`docs/board-amoled-2.06-watch.md`): 410×502 vertical world with rounded corners (radius ~100 px), LCD RST GPIO 8, touch RST GPIO 9, panel powered by ALDO2 (must be turned on before the panel), 30–32 fps (render 6–7 ms, panel transfer ~13 ms), FT3168 with a periodic NACK on idle reads (~every 3.7 s) that is ignored, touch calibration observed on the wrist (x = 0.963·x + 14.8; y = 0.957·y + 13.5). Core's drivers already solve the equivalent in this workspace; this is only for comparison.

**Art.** All drawn by code into an RGB565 buffer: gradients, pure black floor (AMOLED), vignette; fish as polygon + animated tail + earned marks. Dirty-pixel mask per region. Night palette = dimming multiplier. Three-tone 16/24 px icons, converted by `tools/gen_icons.py`.

**Time and sleep.** Philosophy: "shaped by attention, never ruined by absence". Stage 1 (20 min): state saved, panel and touch off, light sleep in 1 s slices (~4.7 mA), a tap resumes. Stage 2: soft power-off via the PMIC (< 40 µA, RTC alive). At boot: loads the save and runs **a single `tank_tick_sleep`** with the real elapsed time, **capped at 7 days**; hunger rises 0.8/h asleep and sleeping counts 25% towards growth. Without an RTC, time starts from the later of build time and save time (never goes back).

**Persistence.** One NVS blob written on events (≤ every 30 s) plus a 10 min heartbeat. The format **only grows at the end**, so new and old versions read the same save.

**Useful numbers.** Hunger 0–10, +0.010/s (from full to hungry ~17 min); self-feeding only if hunger > 7.5; stages fry → juvenile 20 min, adult 90 min, elder 8 h of cared time; traits 0–9 drifting ~1 unit per 6 h; economy with "sand dollars".

**Adopted:** shared core + simulator, a single capped "absence time" tick, a blob that only grows, event saves + heartbeat, a guilt-free philosophy, the code-rendering pattern with a dirty mask. **Not adopted:** deep sleep as is (does not work under the Launcher, see `PET_TECH.md`), the LLM, its drivers (we use `watch_board`).

## 3. Catode32 (moonbench/catode32)

Licence: MIT code; art CC BY-NC-ND 4.0 + trademark clause. **No art is used.** 121 stars, 578 commits, Rust (`esp-hal`) with a desktop emulator. 1-bit 128×64 OLED; a cat made of parts with anchor points.

**Stat layers** (17 stored, 0–100, plus derived `health`). The layers are not separate timers: each behaviour applies a set of changes when it ends and **the size of the change sets the speed**.

| Layer | Stats | Scale |
| --- | --- | --- |
| Fast | fullness, energy, comfort, playfulness, focus | ~daily |
| Medium | fulfillment, cleanliness, intelligence, maturity, affection | ~weekly |
| Slow | fitness, serenity | ~monthly |
| Personality | courage, loyalty, mischievousness, curiosity, sociability | 50 + seed offset |

Example (sleep): energy +35 (+12 if fullness > 60), focus +9, comfort +10, playfulness +15, fullness −5. Idle: comfort −0.4, cleanliness −0.06, serenity +0.0075.

**Damping:** gains × `((100−v)/100)^0.7`, losses × `(v/100)^0.7`; below 25 gains reach ×3 (recovery). Illness (0–10, accumulates per awake minute with bad weather or low needs) reduces gains ×0.8/0.6/0.4; a sleep removes 1.0.

**Behaviour selection:** (1) shelter in bad weather; (2) wander with p = 0.2 (lower with illness); (3) weighted scene exit; (4) stay still with p = (serenity−25)/150; (5) otherwise each behaviour passes its `can_trigger` and scores by `priority` (random range by stats, **lower = more urgent**); recency penalty `50 − 10·position` over the last 5; scores rounded to bins of 10 and random choice within the best bin.

**Wi‑Fi comfort (`wifi_tracker.rs`), the most relevant part:** scan every hour, up to 20 APs by BSSID; two lists (familiar 16, recent 8); per scan +1 if seen, −0.25 if not, removed at ≤ 0, promoted to familiar at count ≥ 5; `in_familiar_location` if any familiar AP is visible; the radio is on only during the scan.

**Time:** 1 game minute = 15 real seconds (day = 6 h); nothing is simulated while off.

**Adopted:** layers by magnitude of change, damping and recovery curve, selection loop, familiar BSSID tracker, illness from neglect (here only as mood/look, never death).

## 4. Original Tamagotchi (P1) and Digimon V-Pet

Sources: the Tamagotchi wiki (P1 and character list), the Care wiki, Wikimon (Ver.1), humulos.com (Color). The open reimplementations (tamalib, TamaTool, anabolyc/Tamagotchi) are GPL-2 and **require a Bandai ROM**: not used, only their documentation is read.

**P1:** 4 hunger hearts and 4 happiness hearts; discipline 0–100% (+25% per correct scolding); weight (meal +1, snack +2 and +1 heart); age +1 per day. **Care mistake:** the attention icon lights up for an empty meter or the light on during sleep; if not attended within **15 min** it counts as a mistake. Discipline mistake: an unanswered false call. Both accumulate as baby and child.

| Stage | When | Result |
| --- | --- | --- |
| Egg | 5 min | Babytchi |
| Babytchi | 65 min | Marutchi |
| Marutchi | 48 h | Tamatchi with 0–2 mistakes; Kuchitamatchi with 3+ |

Adults: better care → longer-lived adult (Mametchi 15–16 days with 0–2 mistakes and 0 discipline; Kuchipatchi 5–6 days with 3+ mistakes; Tarakotchi 3–4 days with many). Sources disagree on some thresholds.

**Digimon Ver.1:** care mistake after 20 min of an empty meter or the light on (both empty at once counts 1); counters (training, overfeeding, sleep disturbances) **reset at every evolution**; a "fallback" form (Numemon) if nothing matches. Color: timers 10 min / 12 h / 24 h / 36 h / 48 h; calls expire after 10 min (hearts) or 1 h (light).

**Adopted:** care mistakes as the branch axis, an attention window before counting the mistake, per-stage counters, a likeable fallback form. **Not adopted:** death, longevity tied to branch (here nothing is irreversible), battles.

## 5. Eyes and faces

| Project | Licence | Use |
| --- | --- | --- |
| espp `expressive_eyes` (esp-cpp/espp, ESP-IDF component) | **MIT** | 9 expressions, `look_at`, automatic blinking, blended transitions; **draws through callbacks**, can be plugged into an own renderer. Candidate direct reference for the face logic. |
| FluxGarage RoboEyes | **GPL-3.0** | Ideas only: values that move halfway to the target every frame (`cur = (cur+next)/2`, 50 fps); eyelids as background-coloured triangles (TIRED lowers the outer corners, ANGRY the inner ones, HAPPY covers the lower half); blink every 1 s + 0–4 s, saccades every 1 s + 0–3 s. |
| Lumo (Aymo/Lumo) | GPL-3.0 | Reaction ideas only (see below). Same hardware family (AMOLED 1.75). |
| esp32-eyes (Playful Technology) | GPL-3.0 | Reference only. |

**Lumo's reactions (as ideas):** tap → happy 2.5 s; double tap → surprise 2 s; tap spam (4 weighted in 1.5 s) → angry 3 s and ignores touch; picking it up (deviation ≥ 0.20 g over a slow mean α 0.03, 50 Hz sampling, 1.5 s cooldown) → fright 3.5 s; USB plugged → love 2 s; unplugged → angry; battery ≤ 20% → sleepy face by default; 5 min idle → sleeps.

**Pwnagotchi** (GPL-3, attacks networks: face and mood ideas only): mood by epochs (scan cycles): excited after 10 active, bored after 15 inactive, sad after 25, angry at double, lonely after 5 without interaction. Usable idea: count nutrition per scan cycle.

## 6. Other projects with food from signals

| Project | Licence | Notes |
| --- | --- | --- |
| Macagotchi (SpaceMonkeyAlfa) | MPL-2.0 | Passive; happiness from **unique SSIDs of the day**, daily streak, scan every 30 s. Idea: daily novelty and streak. |
| Dragotchi (Flipper Zero) | GPL-3 | Foraging by sub-GHz RSSI, receive only; full care cycle; adult by care score (≥ 90 = immortal); offline simulation. Good design reference. |
| Palnagotchi (M5) | MIT | Only announces itself on the pwngrid network and counts friends. |
| Minigotchi-ESP32, Sablina, Tamafi-CYD | GPL / no licence | Send deauth or audit security: **active**, dropped. |
| StackChan-Gotchi | unclear | ESP-IDF + LVGL; possible architecture reading. |
| tamago-ai | MIT README, no LICENSE | Egg→adult stages drawn with CSS box-shadow; interesting concept, immature. |
| SamFirn/hatch | all rights reserved | 211 creatures defined by code (ASCII silhouettes + eyes/mouth): shows that **code silhouette + face layer** supports an evolution tree. Not reusable. |

## 7. Assets and art

### 7.1 Main finding
**No freely licensed pack has the same creature in several stages with care animations.** Every option requires making the face and the animation.

### 7.2 Packs reviewed

| Pack | Licence | Contents | Verdict |
| --- | --- | --- | --- |
| Openmon Set 1 / Set 3 (Screen Smith, itch) | CC0 | 64×64 static; Set 1 with a starter line that looks like 3×3 stages (to verify on download); Set 3 with a 6-member steel line | **Best CC0 with stages.** Pokémon style, no animation or faces. Reference or placeholder. Avoid Set 5 and the "Wolf Line" (marked as AI). |
| Shibu Front Sprites | CC0 | 19 64×64 sprites: base + one evolution per type | Fits "one baby, several adults"; no juvenile. |
| Tiny Creatures (Clint Bellanger) | CC0 | 180 16×16 sprites (real art ~12×14), 2 px outline | Consistent, no stages or faces. For minor creatures or icons. |
| Tuxemon | GPL-3 code; art **per item** (mostly CC-BY-SA 4.0, CC0, PD, CC-BY; **13 NC**) | 412 64×64 sheets with evolution YAML | The only large set with evolution data, but uneven style and requires filtering licences and keeping attributions. |
| DawnLike 1.81 | CC-BY 4.0 | hundreds of 16×16 monsters with 2 frames, DB16 palette | Consistent, but roguelike. |
| 0x72 DungeonTileset II, Chare, Blob, Hexany, Ninja Adventure | CC0 | various | Poor fit (dungeon, no stages); Blob (32×32) works as a "baby" reference. |
| Kenney (Tiny Dungeon, 1-Bit, Monster Builder) | CC0 | 16×16 tiles; Monster Builder: 178 vector parts | Monster Builder is a good reference for a **combinable parts system**. |
| megupets (OpenGameArt) | CC0 (one dual CC-BY) | creatures with expressions | Probably large illustration, not pixel art (unverified). |

**Dropped or flagged:** Pipoya and Oryx (no redistribution), akoro "Evolving Pixel Mons" (53 creatures × 5 stages, **paid** and ambiguous licence; only after reading its licence file), Worthypie Fakemon (AI-assisted, own terms), unlicensed itch packs (Mono Pets 16, Monster Raising misc, Tamacutechi: only with written confirmation from the author), Tamaguino/ArduinoGotchi (GPL, or require a ROM), oneko (public domain, avoid the fan-art bitmaps).

### 7.3 Procedural generators

| Project | Licence | Idea |
| --- | --- | --- |
| zfedoran/pixel-sprite-generator (Dave Bollinger's method) | MIT | 2D template with empty/body/body-or-border/always-border cells; randomised, mirrored, outlined and shaded. ~200 lines, **portable to C**. |
| ZzSprite (Frank Force) | MIT | Symmetric sprites by seed; **mutate** mode (mutates shape or colour): fits "the creature evolves". |
| Sprator (yurkth) | MIT | 4×8 noise + cellular automaton + mirror + outline. Useful for egg patterns and spots. |
| Deep-Fold SpriteGenerator | MIT (code) | Palette and shape generation by cellular automaton (GDScript). |
| Procedural Fakemon Engine, TiMoGen, IBOL | no licence or closed | Concept only (SDF + parametric faces; parts). |

### 7.4 Palettes (AMOLED)
Colour palettes have no effective copyright. **Sweetie-16** (GrafxKid): its darkest colour is a navy blue (not black), so it works as a visible outline on a black background. PICO-8 includes `#000000`, which disappears on AMOLED. Rule: dark coloured outline or light border, never pure black.

### 7.5 Tools and the legal status of AI
Editors: Pixelorama (MIT), LibreSprite (GPL-2), Aseprite (EULA; ~$20 or build it). All export PNG + JSON convertible to C arrays. On AI-generated art: the US Copyright Office guidance (2025-01-29) says prompts alone are not authorship and the Supreme Court declined Thaler v. Perlmutter on 2026-03-02; in practice, raw AI art is probably not protectable. If AI is used, redraw by hand and declare it in the README. If art is commissioned, require CC0 or CC-BY by contract.

## 8. What is adopted (summary)

1. **Food from scans:** TamaFi rescaled (`food = min(35, 2·networks + 3·strong)`, etc.) + novelty by BSSID (Catode32/Macagotchi) + daily cap. Scan every 5–15 min on the wrist, not every 8–15 s.
2. **Decisions:** desire (TamaFi) + recency penalty and randomness within the best bin (Catode32).
3. **Stat speeds:** by magnitude of change + `^0.7` damping + recovery below 25; health as a weighted mix.
4. **Evolution:** care mistakes with a 15 min attention window (P1), counters reset per stage (Digimon), a likeable fallback form; no death.
5. **Absence time:** a single simulation tick for the gap, capped at 7 days, event saves + heartbeat, a blob that only grows (pocket-tank).
6. **Face and reactions:** own logic in the RoboEyes/espp style (halfway to the target, eyelids as masks), Lumo's reactions, Pwnagotchi's moods by epoch.
7. **Art:** hand-made masks + a seed that mutates per stage + face and animations by code, adapted Sweetie-16 palette. CC0 packs only as reference/placeholder and for icons.
