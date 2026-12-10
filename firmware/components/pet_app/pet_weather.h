#pragma once

// Network jobs for the Meteo app (fork esp32-watch). See pet_weather.c. Firmware only: the UI
// side (g_net, net_request, net_config_*) is in pet_priv.h and also exists in tools/uisim.
#include <stdbool.h>
#include <stdint.h>

void weather_init(void);   // at boot, after NVS: Wi-Fi/CAP settings and the cached weather
bool net_pending(void);    // a job from the Meteo app is waiting (radio_task)
void net_run(void);        // radio_task only: runs it (radio on, then off again)

// pet_app.c
void pet_clock_set_local(int64_t local_s);   // sets the RTC and the system clock (local seconds)
void pet_radio_kick(void);                   // wakes radio_task for a job
