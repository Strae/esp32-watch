// Card writer for the esp32-watch microSD (tools/sdwriter/README.md). Mounts the card like the
// BSP (SDMMC 1-bit: CLK GPIO2, CMD GPIO1, D0 GPIO3, never formats) and answers line commands
// on the USB serial port; every answer line starts with "@@ ":
//   PING                      -> @@ PONG
//   INFO                      -> @@ OK <total_kb> <free_kb>
//   LS <dir>                  -> @@ F <size> <name> / @@ D <name> ..., then @@ END
//   MKDIR <dir>               -> @@ OK (also when it exists)
//   PUT <path> <size> <crc32> then <size> raw bytes -> @@ OK <size> | @@ ERR <why>
// PUT writes <path>.part and renames it over <path> only when the CRC matches. Nothing is
// ever deleted except the file being replaced.
#include <dirent.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "driver/sdmmc_host.h"
#include "driver/usb_serial_jtag.h"
#include "esp_rom_crc.h"
#include "esp_vfs_fat.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sdmmc_cmd.h"

#define ROOT "/sdcard"
#define BUF 4096

static sdmmc_card_t *s_card;

static void say(const char *fmt, ...)
{
    char b[400];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(b, sizeof(b) - 1, fmt, ap);
    va_end(ap);
    if (n < 0) {
        return;
    }
    if (n > (int)sizeof(b) - 2) {
        n = sizeof(b) - 2;
    }
    b[n++] = '\n';
    usb_serial_jtag_write_bytes(b, n, pdMS_TO_TICKS(1000));
}

static int read_exact(uint8_t *p, int n, int timeout_ms)
{
    int got = 0;
    while (got < n) {
        const int r = usb_serial_jtag_read_bytes(p + got, n - got, pdMS_TO_TICKS(timeout_ms));
        if (r <= 0) {
            return got;
        }
        got += r;
    }
    return got;
}

static bool read_line(char *line, int max)
{
    int k = 0;
    for (;;) {
        uint8_t c;
        if (usb_serial_jtag_read_bytes(&c, 1, portMAX_DELAY) != 1) {
            continue;
        }
        if (c == '\n') {
            line[k] = 0;
            return true;
        }
        if (c != '\r' && k < max - 1) {
            line[k++] = (char)c;
        }
    }
}

static bool safe_path(const char *p) { return p[0] == '/' && !strstr(p, ".."); }

static void cmd_put(char *args)
{
    char *path = strtok(args, " ");
    char *size_s = strtok(NULL, " ");
    char *crc_s = strtok(NULL, " ");
    if (!path || !size_s || !crc_s || !safe_path(path)) {
        say("@@ ERR usage");
        return;
    }
    const long size = strtol(size_s, NULL, 10);
    const uint32_t want = (uint32_t)strtoul(crc_s, NULL, 16);
    char full[300], part[310];
    snprintf(full, sizeof(full), ROOT "%s", path);
    snprintf(part, sizeof(part), "%s.part", full);
    FILE *f = fopen(part, "wb");
    say(f ? "@@ GO" : "@@ ERR open");   // the PC sends the bytes only after GO
    if (!f) {
        return;
    }
    static uint8_t buf[BUF];
    uint32_t crc = 0;
    long left = size;
    bool ok = true;
    while (left > 0) {
        const int n = read_exact(buf, left < BUF ? (int)left : BUF, 3000);
        if (n <= 0) {
            ok = false;
            break;
        }
        crc = esp_rom_crc32_le(crc, buf, (uint32_t)n);
        if (ok && fwrite(buf, 1, (size_t)n, f) != (size_t)n) {
            ok = false;   // keep reading, so the stream stays in step
        }
        left -= n;
    }
    if (fclose(f) != 0) {
        ok = false;
    }
    if (!ok || left > 0 || crc != want) {
        unlink(part);
        say("@@ ERR %s", left > 0 ? "short" : crc != want ? "crc" : "write");
        return;
    }
    unlink(full);   // FAT rename does not replace
    if (rename(part, full) != 0) {
        say("@@ ERR rename");
        return;
    }
    say("@@ OK %ld", size);
}

static void cmd_ls(const char *dir)
{
    char full[300];
    snprintf(full, sizeof(full), ROOT "%s", dir);
    DIR *d = opendir(full);
    if (d) {
        struct dirent *e;
        while ((e = readdir(d)) != NULL) {
            char p[600];
            snprintf(p, sizeof(p), "%s/%s", full, e->d_name);
            struct stat st;
            if (e->d_type == DT_DIR) {
                say("@@ D %s", e->d_name);
            } else {
                say("@@ F %ld %s", stat(p, &st) == 0 ? (long)st.st_size : -1L, e->d_name);
            }
        }
        closedir(d);
    }
    say("@@ END");
}

void app_main(void)
{
    usb_serial_jtag_driver_config_t ucfg = {.rx_buffer_size = 16384, .tx_buffer_size = 2048};
    usb_serial_jtag_driver_install(&ucfg);

    sdmmc_host_t host = SDMMC_HOST_DEFAULT();
    sdmmc_slot_config_t slot = SDMMC_SLOT_CONFIG_DEFAULT();
    slot.width = 1;
    slot.clk = GPIO_NUM_2;
    slot.cmd = GPIO_NUM_1;
    slot.d0 = GPIO_NUM_3;
    slot.d1 = slot.d2 = slot.d3 = slot.d4 = slot.d5 = slot.d6 = slot.d7 = GPIO_NUM_NC;
    slot.cd = SDMMC_SLOT_NO_CD;
    slot.wp = SDMMC_SLOT_NO_WP;
    const esp_vfs_fat_sdmmc_mount_config_t mcfg = {.format_if_mount_failed = false, .max_files = 4,
                                                   .allocation_unit_size = 16 * 1024};
    const esp_err_t mounted = esp_vfs_fat_sdmmc_mount(ROOT, &host, &slot, &mcfg, &s_card);

    char line[400];
    for (;;) {
        read_line(line, sizeof(line));
        if (!strcmp(line, "PING")) {
            say("@@ PONG %s", mounted == ESP_OK ? "card" : esp_err_to_name(mounted));
        } else if (mounted != ESP_OK) {
            say("@@ ERR no card (%s)", esp_err_to_name(mounted));
        } else if (!strcmp(line, "INFO")) {
            uint64_t total = 0, free_b = 0;
            esp_vfs_fat_info(ROOT, &total, &free_b);
            say("@@ OK %llu %llu", total / 1024, free_b / 1024);
        } else if (!strncmp(line, "LS ", 3)) {
            cmd_ls(line + 3);
        } else if (!strncmp(line, "MKDIR ", 6)) {
            char full[300];
            snprintf(full, sizeof(full), ROOT "%s", line + 6);
            struct stat st;
            say(safe_path(line + 6) && (mkdir(full, 0775) == 0 || stat(full, &st) == 0) ? "@@ OK" : "@@ ERR mkdir");
        } else if (!strncmp(line, "PUT ", 4)) {
            cmd_put(line + 4);
        } else if (line[0]) {
            say("@@ ERR unknown");
        }
    }
}
