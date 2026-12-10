# Timer: Pomodoro and quick timers

A watch app to time work, breaks and cooking. It implements the "Pomodoro and quick timers" proposal of the [project](../../../Project.md). Code: `firmware/components/pet_app/pet_ui_timer.c`. Texts are written in Italian and translated by the language files (button names below are the English ones).

## Features

| Feature | Behaviour |
| --- | --- |
| **Pomodoro** | 25 minutes of focus and a 5-minute short break. After the fourth session the break is long, 15 minutes, then the cycle restarts from 1/4. At the end of a phase it offers the next one ("Start break 5 min", "Start work 25 min") or Stop. |
| **Quick timers** | 1, 3, 5, 10, 15 and 30 minutes, for cooking or short breaks. |
| **Running** | Progress ring, minutes and seconds, current phase. Pause/Resume and Stop buttons, plus Skip in the Pomodoro. |
| **In the background** | The countdown keeps running in another app or on the menu, where it shows under the *Apps* title. |
| **Time's up** | If the screen is off it turns on. The Timer opens with "Time's up!" and an alarm every 2 seconds for a minute; the screen stays on until answered. |
| **Buttons** | BOOT runs the main action: Pomodoro, pause and resume, next phase, OK. PWR silences the alarm; otherwise it returns to Apps with the timer still running. |

## How it works

- Time is measured with the chip's monotonic counter (`esp_timer`), so it does not depend on the RTC or on clock changes. It keeps counting in light sleep on battery.
- With the screen off, the firmware gives `watch_power_screen_off()` the time left as its timeout. When it expires the screen turns on and the shell opens the Timer.
- The alarm uses the speaker. It sounds even with the Tamagochi's volume at zero or with the pet asleep, at least at medium volume (`pet_sound_alarm()`).
- The timer is not saved: a restart clears it.

## Status on 2026-12-05

- **Checked in the simulator** with `tools/uisim/scripts/apps.txt`: a 1-minute timer left running outside the app, alarm and automatic opening, Pomodoro cycle with pause, skip and short break.
- **Installed on the board.** The alarm used to be silent because it followed the Tamagochi's volume, which was zero on the board; fixed. Still to try: alarm with the screen off, on USB and on battery.
- **Languages**: texts are translated by the files on the microSD (see [sdcard/README.md](../../../firmware/sdcard/README.md)): Italian, English, Spanish, German and Japanese.

## Ideas

- Countdown on the watch face.
- Configurable Pomodoro lengths and cooking presets, saved in NVS.
- A timer that survives a restart, saving the deadline in UTC.
- Daily statistics of completed sessions.
