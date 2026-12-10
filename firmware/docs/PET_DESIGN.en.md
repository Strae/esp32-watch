> **English translation** of [PET_DESIGN.md](PET_DESIGN.md), from the original ESP32Watch-Pet project by Sethyrus (MIT, <https://github.com/Sethyrus/ESP32Watch-Pet>). It describes upstream as of 2026-10-18 (where the pet never dies); this fork's life cycle with illness, death and rebirth is in [FORK.md](../FORK.md).

# Pet Design v2: product specification

Status: **v2 in development** (2026-10-18). It replaces design v1 (in the git history), which turned out simple, unclear and dependent on wearing the watch: Wi‑Fi was the only food source and nothing the player did relieved boredom. Decisions are in `DECISIONS.md` (R16 onwards); technical matters in `PET_TECH.md`; art in `STYLEGUIDE.md`. The numbers are initial and are calibrated with the bots in `tests/` (section 13).

## 1. Pillars

1. **Every visit has something to do** (30 s to 2 min) and a visible reward: coins, experience, a reaction.
2. **You play with the creature**, not just look at it: minigames starring it and direct gestures (petting, cleaning, feeding).
3. **Every need has a clear action that fixes it** and an icon that says what it wants.
4. **Visible progress:** level, coins, evolution with hints, album of forms, accessories.
5. **It can be played entirely at home.** Wi‑Fi adds extras and collection, it is never required.
6. **Forgiving:** it never dies; neglect only slows things down and changes the adult variant.

## 2. Loop

```text
visit ─► look at the bubble (what it wants) ─► care: eat · clean · sleep · petting
   │                                          │
   └► minigame (fun + coins + training) ◄┘
                │
     coins ─► food, medicine, accessories
     experience ─► level ─► evolution (age + level)
     training ─► adult branch      care ─► adult variant
     Wi‑Fi (background) ─► signals: coins, treats, accessories, album
```

Long term: adult ─► **new generation** (new egg; coins, accessories, signals and album are kept) ─► complete the album of forms.

## 3. Needs

Four bars from 0 to 100, always visible with their icon under the time.

| Need | Drops (awake) | Fixed by |
| --- | --- | --- |
| **Food** | 9/h; at night ×0.25 | Eat (section 4) |
| **Fun** | 8/h; at night, none | Play (minigames), petting (a little), cake, wishes |
| **Hygiene** | 3/h + 6/h per dropping on the floor; at night 1/h | Clean (removes droppings and bathes) or tap each dropping |
| **Energy** | 4/h; −8 per minigame | Sleep: always at night; by day, a 30 min nap |

- **Droppings:** food fills the tummy; with tummy ≥ 60 and ≥ 90 min since the last one, a dropping appears (at most 4). Roughly one dropping every two meals. Tapping one cleans it: +1 coin, +2 hygiene, +2 XP.
- **Sick:** with hygiene ≤ 10 or ≥ 3 droppings for 60 active minutes it gets sick. Sick: food and fun gains are halved, energy drops ×1.5 and it cannot play. Cured with **Medicine** or by itself after 12 h. Counts as a care mistake.
- **Care mistake:** food, fun or hygiene ≤ 5 for 30 active minutes (or sick). Absences: as v1, at most 1 mistake per 12 h and 2 per absence.
- **Mood** (the face) is derived from the needs: their average, floored at the worst. It is no longer a bar of its own.

**Bubble:** above the creature appears the icon of what it needs most, in this order: sick (medicine) → food < 25 → hygiene < 25 or ≥ 2 droppings (soap) → energy < 20 (moon) → fun < 25 (ball) → active wish (star with its icon). Tapping the bubble opens what fixes it.

## 4. Coins and food

Coins (●). You start with 20.

| Earn | How much |
| --- | --- |
| Minigame | 2–15 depending on score |
| Wish granted | 5 + level (max 20) |
| First visit of the day | 5 + 2 per streak day (max +10) |
| Cleaning a dropping | 1 |
| Level up | 10 |
| New Wi‑Fi signals | 1 per signal (max 15/day) |

**Eat** shows the menu: tapping a dish buys it and feeds it in one gesture. Signal treats (Wi‑Fi) and bought medicine are kept in the inventory.

| Dish | Price | Food | Fun | XP | Tummy |
| --- | --- | --- | --- | --- | --- |
| Bread | 3 | +25 | 0 | 2 | 30 |
| Fruit | 5 | +15 | +5 | 3 | 15 |
| Stew | 8 | +45 | +5 | 4 | 45 |
| Cake | 10 | +10 | +25 (half if it already had cake today) | 4 | 25 |
| Signal treat | Wi‑Fi only | +20 | +15 | 15 | 20 |
| Medicine | 20 | cures sickness | — | 2 | 0 |

- **Favourite dish** (one of the four, set by the seed): +10 fun and +2 extra XP, with a love face. Discovered by trying it, then shown in the album.
- With food ≥ 95 it does not want to eat ("Está lleno", it's full). At night it sleeps and does not eat.
- **Free bread:** without coins for the cheapest dish, bread costs nothing (R25). So it can always eat.

## 5. Minigames

They last 20 to 40 s, are played with the finger and star the creature. They cost 8 energy and cannot be played with less than 10 energy, when sick or at night. Performance 0–100 per game:

- Fun: +15 + 25 × performance/100.
- XP: 10 + performance/10.
- Coins: 2 + 13 × performance/100.
- Training of its attribute: 2 + performance/10.

| Game | Attribute | From | Mechanics |
| --- | --- | --- | --- |
| **Catch** (Atrapa) | Agility | level 1 | 30 s in a meadow; the sky turns to sunset as time runs out. The creature follows the finger along the bottom; food (+1), stars (+3) and lightning (−2 and stuns 0.7 s) fall. With a streak of 5 or more, food is worth double (×2). Speed rises over time. |
| **Memory** (Memoria) | Wits | level 1 | On a stage with a curtain, four coloured keys each with its note. The creature dances the sequence (jumps and looks towards each key), which grows from 3, and you must repeat it. Each round is faster. Ends on a mistake or after 6 rounds. |
| **Weights** (Pesas) | Strength | level 2 | Precision, in a gym. An arrow moves back and forth over a gauge; tap when it is in the green zone (in the light centre, "¡Perfecto!"). There are 5 weights: each narrows the zone and speeds up the arrow. 3 lives; missing or taking more than 8 s costs one. |

**Difficulty by level (R27):** the higher the creature's level, the more lightning and faster falling in Catch, faster sequences in Memory, and narrower zone and faster arrow in Weights (up to level 10). The perfect bot still scores ≥ 90 at level 10.

At the end, a card with the score, the record and the winnings, and the "Otra vez" (again) and "Salir" (exit) buttons.

## 6. Wishes

Every 60–150 awake minutes, the creature asks for something specific for 2 h: a dish, a game, petting (3), cleaning (only if there are droppings or hygiene < 60) or seeing a new signal (only if it has seen one in the last 3 days). Granting it gives coins, 15 XP and +10 fun. If it expires nothing happens. The first wish comes 10 min after hatching.

## 7. Progress

### Level

XP from everything you do (tables above, plus petting +1 up to 5/h, cleaning +3, daily visit +10, new signal +1). Going from level n to n+1 takes 40 × n XP. Level unlocks games and shop accessories.

### Evolution

| Stage | Entered when |
| --- | --- |
| Egg | at the start; hatches after 2 min with the screen on (cracks before) |
| Baby | on hatching |
| Juvenile | level ≥ 3 and age ≥ 12 h (forced at 3 days) |
| Adult | level ≥ 6 and age ≥ 3 days (forced at 10 days) |

**Adult branch = what it trained most** as baby and juvenile:

- Agility → **Jumper** (Saltarín, the old "Explorer").
- Wits → **Sage** (Sabio, big-headed, with antenna).
- Strength → **Strongman** (Forzudo, wide, with arms).
- If it barely played (total training < 25) → **Homebody** (Hogareño).

**Variant = how it was cared for as a juvenile:** Polished (≤ 1 mistake and average mood ≥ 52), Clumsy (≥ 4 mistakes), Rare (average mood < 30), Normal (the rest). With the bots: the active player gets Polished, the casual Normal and neglect Rare. Four branches by four variants give **16 forms** for the album.

### Generations and album

With an adult of ≥ 3 days, "Nueva generación" (new generation): the adult goes on a journey (it never dies) and leaves an egg with another seed. Coins, accessories, signals and album are kept. The **album** keeps the forms obtained (silhouettes for the missing ones), the dishes tried and the records.

### Accessories

Bought in the Shop (More → Shop) or earned with signals, and put on or taken off in the Wardrobe; only one at a time. Drawn by code on the head.

| Accessory | Price | From |
| --- | --- | --- |
| Bow | 60 | level 2 |
| Flower | 80 | level 3 |
| Cap | 110 | level 4 |
| Glasses | 150 | level 5 |
| Top hat | 220 | level 7 |
| Crown | 400 | level 10 |
| Radar | — | 30 signals |
| Pith helmet | — | 100 signals |

## 8. Wi‑Fi: the sense of smell

Wi‑Fi goes from being the food to **optional exploration**. While the app is active (also with the screen off), the creature "sniffs" the surrounding networks; as in v1 this stays passive, with salted hashes and no SSIDs.

- Each **new signal** (a network never seen, with v1's familiarity table) adds to the lifetime signal counter and gives +1 coin and +1 XP (at most 15 a day). Each has a 1/6 chance of leaving a **signal treat**.
- A scan with many networks (≥ 15, or ≥ 3 open) gives an extra treat (30 min cooldown).
- **Signal milestones:**
  - 10 → 25 coins.
  - 30 → Radar.
  - 60 → 3 treats.
  - 100 → Pith helmet.
  - 200 → 100 coins.
- At home the networks are always the same: it gives almost nothing, and it is not needed.

## 9. Interaction in the scene

- The creature **walks around**, jumps, looks and sits by itself; if it needs something it stops facing the player with the bubble.
- **Touching it** = petting: hearts, +3 fun (up to 15/h). Four taps in a row make it dizzy.
- **Tapping a dropping** cleans it with a sparkle.
- **Tapping the bubble** = shortcut to what it asks for.
- Reactions to USB charging (love) and low battery, as v1.
- **Nap:** the creature sleeps 30 min, energy rises +40 and it can be woken by touching it.
- **Head or belly:** touching the head pets it (hearts); touching the belly tickles it (it laughs).
- **Greeting:** when the screen turns on, if it is awake, it jumps and greets.
- **Activities on its own (R28):** about every half minute, if it needs nothing, it does what it trains most: the Catch player plays with a ball, the Weights one lifts a weight, the Memory one reads a book and the one that barely plays dozes. So training shows in the scene before evolution.
- **It looks at you:** while the finger touches the scene, the creature turns its gaze towards it.
- **Random particles (R23):** each burst is different (position, speed, size, life). Hearts, bubbles that rise and pop, coins that spin and bounce, sparks, crumbs when eating, dust when stepping, Z when sleeping, stars on level-up and dizziness.

## 9b. Sound (R22)

8-bit effects generated by code, with the **creature's voice**: chirps that depend on the species (the baby is high; the Strongman, low; the Sage, soft) and vary a little each time. It sounds when greeting, asking for something, with petting, tickles, dizziness, sleep or sickness. Also on actions (eating, droppings, bath, coins, purchase, medicine, level, evolution, wish granted) and in games: in Catch the pitch rises with the streak, in Memory each key has its note and in Weights a tone follows the arrow's position, with a fanfare on "¡Perfecto!". Volume in Settings: Off, Low, Medium or High (default Medium). Silent at night and while it sleeps; menus make no sound.

## 10. Interface

"Pocket toy" look (R26): everything in pixel art and pixel font. The screen is the pet's room: wallpaper, a picture, a plant, a rug and a window showing the time of day (day, sunset or night; at night the light goes off).

```text
┌──────────────────────────────┐
│ 80%        HH:MM             │  battery and time (with hard shadow)
│  Lv 3 ▪▪▪▪▫▫        ● 125     │  level, XP in 6 segments, coins
│  🍖▮▮▮▯▯ 🎾▮▮▯▯▯ 🫧▮▮▮▮▯ ⚡▮▮▮▯▯ │  4 needs in pips (red if < 25)
│   [picture]     [window]     │
│   SCENE 400×280: creature on │
│   its rug, droppings, bubble │
│ [🍖][🎾][🫧][🌙][···]          │  wooden button tray, icons only
└──────────────────────────────┘
```

- **Menus:** RPG window (navy background, white border and dark outline) over the dimmed room; wooden buttons; notices appear in small windows of the same style.

- **More:** Status (needs with numbers, age, attributes, evolution hints), Shop, Wardrobe, Album and Settings (night, sound, test time speed, reset).
- **Gestures:** swiping up opens Eat and down, Status.
- **Buttons:** BOOT opens Eat (or "Otra vez" in a game). PWR goes back: from the root, to the Launcher or, in standalone, turns the screen off.
- Notices and rewards in a banner over the scene ("+8 ●", "¡Nivel 4!", "Ha evolucionado").

## 11. Time, sleep and absence

- **Night** (23–08 by default, adjustable): it sleeps; it does not eat or play; no scans.
- **Screen off = absence.** The watch spends most of the day with the screen off and the engine only advances with it on; when it turns on, the gap is simulated at once. So the "awake" rates of section 3 only apply while looking, and the real pace of the day is set by absence: food at 60%, fun and hygiene at 50%.
- **Absence** (one step on return, capped at 7 days):
  - Floors of food 15, fun 20 and hygiene 10.
  - At most 3 droppings.
  - Energy recovers at night.
  - It does not get sick while away.
  - Care mistakes as in v1.
  - Never worse than "hungry, bored and dirty".

## 12. Privacy

Same as v1: passive scanning and salted hashes only; never SSIDs or MACs.

## 13. How it is tested (R17)

Development does not depend on wearing the watch for days:

1. **Player bots** in `tests/`: simulate weeks in seconds with profiles (active, casual, home only, neglect) and check the criteria below.
2. **Deterministic minigames** with bots that play well, average or randomly: scores in range and increasing difficulty.
3. **PC simulator** (`tools/uisim`): the real interface with LVGL. Scripted, it produces PNG screenshots the agent reviews; it also has an interactive mouse mode.
4. **Time speed** in Settings (×1, ×10, ×60) to see a life cycle on the watch in hours, not days.
5. **On the watch, short tests** (5–10 min) only of what cannot be simulated: touch, smoothness and feel. Power is read from the hourly diary (R14) without dedicated tests.

## 14. Acceptance criteria

| # | Criterion |
| --- | --- |
| B1 | Active player (3 visits/day with games): juvenile on day 1–2, adult on day 4–5. Casual (1 visit/day): adult on day 7–10. Neglect (1 visit every 3 days): adult on day 10 (forced). |
| B2 | At home only (no new signals), an active player gets there as fast as one who goes out: Wi‑Fi does not set the pace. |
| B3 | Playing mostly one game gives its branch in ≥ 95% of seeds; without playing, Homebody. All 4 branches are reachable. |
| B4 | Economy: an active player never runs out of food and by the third day can afford ≥ 1 accessory (≥ 60 coins). In 14 days it earns about what all accessories cost. |
| B5 | 7-day absence: food ≥ 15, fun ≥ 20, hygiene ≥ 10, droppings ≤ 3, no sickness, added mistakes ≤ 2. |
| B6 | No death state exists; every need has an action that raises it. |
| B7 | Determinism: same seed and same script give the same result. |
| B8 | Migration: a v2 save (the watch's) loads as a valid v3, keeps age, stage and branch, and converts the pantry into inventory. A truncated save is rejected. |
| B9 | No BSSID or SSID in clear in the save. |
| B10 | Minigames: a perfect bot averages performance ≥ 90 (minimum ≥ 60), a random one ≤ 30 on average, and no game exceeds 45 s. |

### Status (`make -C tests test`, 2026-10-18)

All green (4,964 engine checks and 1,807 game checks, also with ASan/UBSan). Bots, 200 seeds per profile:

| Profile | Juvenile | Adult | Variant | Coins day 3 |
| --- | --- | --- | --- | --- |
| Active (3 visits, 2 games) | day 1 | day 4–5 | Polished | ≥ 186 |
| Active, always at home | day 1 | day 4–5 | Polished | ≥ 186 |
| Casual (1 visit, 1 game) | day 2–4 | day 8–11 | Normal | ≥ 48 |
| Neglect (1 visit every 3 days) | day 4 | day 11 (forced) | Rare | ≥ 38 |

Playing mostly one game gives its branch 100% of the time; without playing, Homebody 100%.
