/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "remote_ctrl.h"
#include "esp_app_desc.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "rf_transmitter.h"
#include "stage_app.h"
#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

static atomic_int last_command_error;

const char *remote_ctrl_reset_reason(void) {
    switch (esp_reset_reason()) {
    case ESP_RST_POWERON: return "power_on";
    case ESP_RST_EXT: return "external";
    case ESP_RST_SW: return "software";
    case ESP_RST_PANIC: return "panic";
    case ESP_RST_INT_WDT: return "int_wdt";
    case ESP_RST_TASK_WDT: return "task_wdt";
    case ESP_RST_WDT: return "watchdog";
    case ESP_RST_DEEPSLEEP: return "deep_sleep";
    case ESP_RST_BROWNOUT: return "brownout";
    case ESP_RST_SDIO: return "sdio";
    case ESP_RST_USB: return "usb";
    case ESP_RST_JTAG: return "jtag";
    case ESP_RST_EFUSE: return "efuse";
    case ESP_RST_PWR_GLITCH: return "power_glitch";
    case ESP_RST_CPU_LOCKUP: return "cpu_lockup";
    default: return "unknown";
    }
}

static bool parse_uint(const char *text, unsigned long *out) {
    if (!text || text[0] < '0' || text[0] > '9')
        return false;
    errno = 0;
    char *end = NULL;
    *out = strtoul(text, &end, 10);
    return !errno && end && !*end;
}

static bool apply_field(stage_config_t *c, const char *field, const char *val, bool allow_ch_id) {
    unsigned long v = 0;
    if (!strcasecmp(field, "group")) {
        if (!strcasecmp(val, "ALL")) {
            c->group = 0;
            return true;
        }
        if (strlen(val) == 1 && toupper((unsigned char)val[0]) >= 'A' &&
            toupper((unsigned char)val[0]) <= 'E') {
            c->group = (unsigned)(toupper((unsigned char)val[0]) - 'A' + 1);
            return true;
        }
        return false;
    }
    if (!strcasecmp(field, "power")) {
        static const char *const values[] = {"1/128", "1/64", "1/32", "1/16",
                                             "1/8",   "1/4",  "1/2",  "1/1"};
        for (unsigned i = 0; i < 8; i++) {
            if (!strcmp(val, values[i])) {
                c->power = i;
                return true;
            }
        }
        if (parse_uint(val, &v) && v <= 7) {
            c->power = (unsigned)v;
            return true;
        }
        return false;
    }
    if (allow_ch_id && !strcasecmp(field, "id") && !strcasecmp(val, "OFF")) {
        c->id = 0;
        return true;
    }
    if (!parse_uint(val, &v))
        return false;
    if (allow_ch_id && !strcasecmp(field, "ch") && v >= 1 && v <= 32) {
        c->ch = (unsigned)v;
        return true;
    }
    if (allow_ch_id && !strcasecmp(field, "id") && v <= 99) {
        c->id = (unsigned)v;
        return true;
    }
    if (!strcasecmp(field, "count") && v >= 1 && v <= 999) {
        c->count = (unsigned)v;
        return true;
    }
    if (!strcasecmp(field, "interval") && v >= STAGE_INTERVAL_MIN_MS &&
        v <= STAGE_INTERVAL_MAX_MS) {
        c->interval_ms = (uint32_t)v;
        return true;
    }
    return false;
}

int remote_ctrl_status_json(char *buf, size_t cap) {
    if (!buf || !cap)
        return 0;
    stage_ui_t s;
    bool busy = false, armed = false;
    uint32_t shot_us = 0;
    stage_app_snapshot(&s, &busy);
    stage_app_armed_status(&armed, &shot_us);
#if CONFIG_IDF_TARGET_ESP32C3
    const char *chip = "ESP32-C3";
#else
    const char *chip = "ESP32-S3";
#endif
    int n = snprintf(
        buf, cap,
        "{\"chip\":\"%s\",\"ver\":\"%s\",\"busy\":%d,\"armed\":%d,\"mode\":%d,"
        "\"cache\":%d,\"prep\":%d,\"pd\":%u,\"pt\":%u,\"scan\":%d,\"sch\":%u,\"ssec\":%u,\"sc\":%lu,"
        "\"sent\":%u,\"shot_us\":%lu,\"ch\":%u,\"grp\":%u,\"id\":%u,\"pwr\":%u,"
        "\"cnt\":%u,\"intv\":%lu,\"jpwr\":%u,\"nt\":%u,"
        "\"diag\":1,\"reset\":\"%s\",\"up\":%llu,\"err\":\"%s\","
        "\"cmd_err\":\"%s\",\"fault\":%d}",
        chip, esp_app_get_description()->version, busy ? 1 : 0, armed ? 1 : 0, (int)s.mode,
        s.cache_ready ? 1 : 0, s.preparing ? 1 : 0, s.prep_done, s.prep_total, s.scanning ? 1 : 0,
        s.scan_ch, s.scan_seconds, (unsigned long)s.scan_captures, s.sent, (unsigned long)shot_us,
        s.config.ch, s.config.group, s.config.id, s.config.power, s.config.count,
        (unsigned long)s.config.interval_ms, s.joint.power, s.target_count,
        remote_ctrl_reset_reason(), (unsigned long long)(esp_timer_get_time() / 1000),
        esp_err_to_name(s.result), esp_err_to_name(atomic_load(&last_command_error)),
        rf_transmitter_state().fault ? 1 : 0);
    return n > 0 && (size_t)n < cap ? n : (int)(cap - 1);
}

int remote_ctrl_targets_json(char *buf, size_t cap) {
    if (!buf || cap < 4)
        return 0;
    stage_ui_t s;
    stage_app_snapshot(&s, NULL);
    size_t used = 0;
    buf[used++] = '[';
    for (unsigned i = 0; i < s.target_count; i++) {
        int w = snprintf(buf + used, cap - used, "%s{\"ch\":%u,\"id\":%u,\"hits\":%u}",
                         i ? "," : "", s.targets[i].ch, s.targets[i].id, s.targets[i].hits);
        if (w < 0 || used + (size_t)w + 2 >= cap)
            break;
        used += (size_t)w;
    }
    buf[used++] = ']';
    buf[used] = '\0';
    return (int)used;
}

static void write_reply(char *reply, size_t cap, esp_err_t err) {
    if (!reply || !cap)
        return;
    if (err == ESP_OK)
        snprintf(reply, cap, "OK");
    else
        snprintf(reply, cap, "ERR:%s", esp_err_to_name(err));
}

esp_err_t remote_ctrl_exec(const char *line, char *reply, size_t reply_cap) {
    if (!line) {
        atomic_store(&last_command_error, ESP_ERR_INVALID_ARG);
        write_reply(reply, reply_cap, ESP_ERR_INVALID_ARG);
        return ESP_ERR_INVALID_ARG;
    }
    char copy[96];
    strncpy(copy, line, sizeof(copy) - 1);
    copy[sizeof(copy) - 1] = '\0';

    char *argv[5] = {0};
    int argc = 0;
    char *save = NULL;
    for (char *tok = strtok_r(copy, " \t\r\n", &save); tok && argc < 5;
         tok = strtok_r(NULL, " \t\r\n", &save)) {
        argv[argc++] = tok;
    }
    if (argc == 0) {
        atomic_store(&last_command_error, ESP_ERR_INVALID_ARG);
        write_reply(reply, reply_cap, ESP_ERR_INVALID_ARG);
        return ESP_ERR_INVALID_ARG;
    }

    esp_err_t err = ESP_ERR_INVALID_ARG;
    const char *cmd = argv[0];

    if (!strcasecmp(cmd, "shot") || !strcasecmp(cmd, "s") || !strcmp(cmd, "!")) {
        err = stage_app_shot();
    } else if (!strcasecmp(cmd, "bshot") || !strcasecmp(cmd, "b")) {
        err = stage_app_bshot();
    } else if (!strcasecmp(cmd, "probe") && (argc == 2 || argc == 3)) {
        unsigned long ch = 0, id = 0;
        stage_ui_t s;
        stage_app_snapshot(&s, NULL);
        id = s.config.id;
        bool id_ok = true;
        if (argc == 3) {
            if (!strcasecmp(argv[2], "OFF"))
                id = 0;
            else
                id_ok = parse_uint(argv[2], &id);
        }
        if (parse_uint(argv[1], &ch) && id_ok && ch >= 1 && ch <= 32 && id <= 99)
            err = stage_app_probe((unsigned)ch, (unsigned)id);
    } else if (!strcasecmp(cmd, "prange") && argc == 4) {
        unsigned long ch = 0, lo = 0, hi = 0;
        bool lo_ok = !strcasecmp(argv[2], "OFF") ? true : parse_uint(argv[2], &lo);
        bool hi_ok = !strcasecmp(argv[3], "OFF") ? true : parse_uint(argv[3], &hi);
        if (parse_uint(argv[1], &ch) && lo_ok && hi_ok && ch >= 1 && ch <= 32 && lo <= hi &&
            hi <= 99)
            err = stage_app_probe_range((unsigned)ch, (unsigned)lo, (unsigned)hi);
    } else if (!strcasecmp(cmd, "sync")) {
        err = stage_app_sync();
    } else if (!strcasecmp(cmd, "arm")) {
        err = stage_app_arm();
    } else if (!strcasecmp(cmd, "disarm")) {
        err = stage_app_disarm();
    } else if (!strcasecmp(cmd, "stop")) {
        stage_app_stop();
        err = ESP_OK;
    } else if (!strcasecmp(cmd, "prepare")) {
        err = stage_app_prepare();
    } else if (!strcasecmp(cmd, "single") || !strcasecmp(cmd, "stage")) {
        err = stage_app_start_single(false);
    } else if (!strcasecmp(cmd, "once") || !strcasecmp(cmd, "test_once")) {
        err = stage_app_start_single(true);
    } else if (!strcasecmp(cmd, "joint")) {
        err = stage_app_start_joint();
    } else if (!strcasecmp(cmd, "fire")) {
        unsigned long gap = 2;
        if (argc == 1 || (argc == 2 && parse_uint(argv[1], &gap) && gap >= 100 && gap <= 3000))
            err = stage_app_legacy_fire((uint32_t)gap);
    } else if (!strcasecmp(cmd, "scan")) {
        unsigned long ch = 0, secs = 120;
        bool ok = true;
        if (argc >= 2 && (!parse_uint(argv[1], &ch) || ch > 32))
            ok = false;
        if (argc >= 3 && (!parse_uint(argv[2], &secs) || secs < 1 || secs > 300))
            ok = false;
        if (ok && argc <= 3)
            err = stage_app_scan_ex((unsigned)ch, (unsigned)secs, false);
    } else if (!strcasecmp(cmd, "bscan")) {
        unsigned long ch = 0, secs = 18;
        bool ok = true;
        if (argc >= 2 && (!parse_uint(argv[1], &ch) || ch > 32))
            ok = false;
        if (argc >= 3 && (!parse_uint(argv[2], &secs) || secs < 3 || secs > 60))
            ok = false;
        if (ok && argc <= 3)
            err = stage_app_scan_ex((unsigned)ch, (unsigned)secs, true);
    } else if (!strcasecmp(cmd, "set") && argc == 3) {
        stage_ui_t s;
        stage_app_snapshot(&s, NULL);
        stage_config_t c = s.config;
        if (apply_field(&c, argv[1], argv[2], true))
            err = stage_app_set(&c);
    } else if (!strcasecmp(cmd, "jset") && argc == 3) {
        stage_ui_t s;
        stage_app_snapshot(&s, NULL);
        stage_config_t c = s.joint;
        if (apply_field(&c, argv[1], argv[2], false))
            err = stage_app_set_joint(&c);
    } else if (!strcasecmp(cmd, "tadd") && argc == 3) {
        unsigned long ch = 0, id = 0;
        bool id_ok = !strcasecmp(argv[2], "OFF") ? true : parse_uint(argv[2], &id);
        if (parse_uint(argv[1], &ch) && id_ok && ch >= 1 && ch <= 32 && id <= 99)
            err = stage_app_add_target((unsigned)ch, (unsigned)id);
    } else if (!strcasecmp(cmd, "tdel") && argc == 2) {
        unsigned long idx = 0;
        if (parse_uint(argv[1], &idx) && idx < STAGE_TARGET_MAX)
            err = stage_app_remove_target((unsigned)idx);
    } else if (!strcasecmp(cmd, "tclear")) {
        err = stage_app_clear_targets();
    }

    atomic_store(&last_command_error, err);
    write_reply(reply, reply_cap, err);
    return err;
}
