#pragma once

// microSD and the Studio web server (fork esp32-watch). See pet_media.c. Firmware only: the UI
// side (g_media, media_request) is in pet_priv.h and also exists in tools/uisim.
#include <stdbool.h>
#include <stdint.h>

void media_init(void);              // at boot, after NVS: the wallpaper picked in Galleria
void media_lang_boot(void);         // at boot, before the UI: the language from /sdcard/lang
bool media_server_start(void);      // radio_task (NET_SERVE), Wi-Fi connected: mounts the card, starts the server
void media_server_stop(void);
uint32_t media_server_idle_s(void); // seconds since the last request (or since start)
