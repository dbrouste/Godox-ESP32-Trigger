/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "esp_app_desc.h"
#include "esp_chip_info.h"
#include "esp_console.h"
#include "esp_event.h"
#include "esp_flash.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "godox_protocol.h"
#include "godox_trigger.h"
#include "nvs_flash.h"
#include "rf_receiver.h"
#include "rf_transmitter.h"
#include "remote_ctrl.h"
#include "stage_app.h"
#include "stage_board.h"
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
static bool number(const char *text, unsigned long *out) {
    if (!text || text[0] < '0' || text[0] > '9')
        return false;
    errno = 0;
    char *end;
    *out = strtoul(text, &end, 10);
    return !errno && !*end;
}
static int fire_cmd(int argc, char **argv) {
    unsigned long gap = GODOX_TEST_GAP_DEFAULT_MS;
    if (argc > 2 || (argc == 2 && (!number(argv[1], &gap) || gap < GODOX_TEST_GAP_MIN_MS ||
                                   gap > GODOX_TEST_GAP_MAX_MS))) {
        puts("fire [100..3000 ms]; omit for legacy 2ms");
        return 1;
    }
    esp_err_t e = stage_app_legacy_fire(gap);
    printf("Legacy TEST sequence: %s; fixed CH08/ID OFF, two TEST commands\n", esp_err_to_name(e));
    return e != ESP_OK;
}
static int stop_cmd(int argc, char **argv) {
    (void)argc;
    (void)argv;
    stage_app_stop();
    puts("Stop requested; worker will release RF");
    return 0;
}
static int stage_cmd(int argc, char **argv) {
    (void)argv;
    if (argc != 1)
        return 1;
    esp_err_t e = stage_app_start();
    printf("Finite stage sequence: %s\n", esp_err_to_name(e));
    return e != ESP_OK;
}
static int dryrun_cmd(int argc, char **argv) {
    unsigned long gap = GODOX_TEST_GAP_DEFAULT_MS;
    if (argc > 2 || (argc == 2 && (!number(argv[1], &gap) || gap < 100 || gap > 3000)))
        return 1;
    return godox_trigger_dryrun_with_gap(gap) != ESP_OK;
}
static void config_print(const stage_ui_t *s) {
    char group[8], id[8];
    if (s->config.group)
        snprintf(group, sizeof(group), "%c", 'A' + s->config.group - 1);
    else
        strcpy(group, "ALL");
    if (s->config.id)
        snprintf(id, sizeof(id), "%u", s->config.id);
    else
        strcpy(id, "OFF");
    printf("Stage CH%02u group=%s ID=%s power=1/%u count=%u interval=%lu ms\n", s->config.ch, group,
           id, 128u >> s->config.power, s->config.count, (unsigned long)s->config.interval_ms);
    puts("Group chooses power configuration (ALL=A..E); TEST broadcasts to matching CH/ID. Optical "
         "feedback unavailable.");
}
static int status_cmd(int argc, char **argv) {
    (void)argc;
    (void)argv;
    stage_ui_t s;
    bool busy;
    stage_app_snapshot(&s, &busy);
    rf_state_t rf = rf_transmitter_state();
    printf("FW %s / IDF %s; busy=%d mode=%d sent=%u last=%s\n", esp_app_get_description()->version,
           esp_app_get_description()->idf_ver, busy, s.mode, s.sent, esp_err_to_name(s.result));
    printf("RF initialized=%d fault=%d last PLAY+cleanup=%lu us\n", rf.initialized, rf.fault,
           (unsigned long)rf.last_window_us);
    printf("Cache ready=%d preparing=%d phase=%u wave=%u group=%u progress=%u/%u; first TEST "
           "dispatch delay=%lu ms\n",
           s.cache_ready, s.preparing, s.prep_phase, s.prep_wave, s.prep_group, s.prep_done,
           s.prep_total, (unsigned long)s.first_test_delay_ms);
    if (s.battery_valid)
        printf("Battery %d mV / ~%d%% (voltage estimate)\n", s.battery_mv, s.battery_percent);
    else
        puts("Battery unavailable (uncalibrated/missing/invalid ADC sample)");
    config_print(&s);
    printf(
        "Page=%d scan=%d channel=%u remaining=%us captures=%lu errors=%lu save=%s targets=%u/32\n",
        s.page, s.scanning, s.scan_ch, s.scan_seconds, (unsigned long)s.scan_captures,
        (unsigned long)s.scan_errors, esp_err_to_name(s.persist_error), s.target_count);
    for (unsigned i = 0; i < s.target_count; i++)
        printf("%u: CH%02u ID%u hits=%u\n", i + 1, s.targets[i].ch, s.targets[i].id,
               s.targets[i].hits);
    return 0;
}
static int rx_dump_cmd(int argc, char **argv) {
    (void)argv;
    if (argc != 1)
        return 1;
    esp_err_t e = stage_app_rx_dump();
    if (e != ESP_OK)
        printf("RXIQ export: %s; see reason above\n", esp_err_to_name(e));
    return e != ESP_OK;
}
static int plan_cmd(int argc, char **argv) {
    (void)argc;
    (void)argv;
    stage_ui_t s;
    stage_app_snapshot(&s, NULL);
    config_print(&s);
    uint32_t hz;
    unsigned wifi;
    int32_t offset;
    godox_channel_plan(s.config.ch, &hz, &wifi, &offset);
    printf("Target=%lu Hz, WiFi CH%u offset=%ld Hz; one TEST command per count; plan does not "
           "transmit\n",
           (unsigned long)hz, wifi, (long)offset);
    puts("Sequence: cached prepare, mode/power if context changed, TEST x count, unprepare, TX "
         "stop.");
    puts("Same RF settings reuse Flash wave cache. PHY kept warm for 30s; stop/errors fully "
         "release it.");
    puts("97-bit properties: 398us software gate; 81-bit TEST: 380us gate. New properties/CH/ID "
         "need board validation.");
    return 0;
}
static int prepare_cmd(int argc, char **argv) {
    (void)argv;
    if (argc != 1)
        return 1;
    esp_err_t err = stage_app_prepare();
    printf("Prepare cache: %s; wait until status shows ready\n", esp_err_to_name(err));
    return err != ESP_OK;
}
static int set_cmd(int argc, char **argv) {
    if (argc != 3) {
        puts("set ch|group|id|power|count|interval VALUE");
        return 1;
    }
    stage_ui_t s;
    stage_app_snapshot(&s, NULL);
    stage_config_t c = s.config;
    unsigned long v = 0;
    if (!strcmp(argv[1], "group")) {
        if (!strcasecmp(argv[2], "ALL"))
            c.group = 0;
        else if (strlen(argv[2]) == 1 && argv[2][0] >= 'A' && argv[2][0] <= 'E')
            c.group = argv[2][0] - 'A' + 1;
        else
            return 1;
    } else if (!strcmp(argv[1], "power")) {
        const char *values[] = {"1/128", "1/64", "1/32", "1/16", "1/8", "1/4", "1/2", "1/1"};
        bool found = false;
        for (unsigned i = 0; i < 8; i++)
            if (!strcmp(argv[2], values[i])) {
                c.power = i;
                found = true;
                break;
            }
        if (!found)
            return 1;
    } else if (!strcmp(argv[1], "id") && !strcasecmp(argv[2], "OFF"))
        c.id = 0;
    else {
        if (!number(argv[2], &v))
            return 1;
        if (!strcmp(argv[1], "ch") && v >= 1 && v <= 32)
            c.ch = v;
        else if (!strcmp(argv[1], "id") && v <= 99)
            c.id = v;
        else if (!strcmp(argv[1], "count") && v >= 1 && v <= 999)
            c.count = v;
        else if (!strcmp(argv[1], "interval") && v >= STAGE_INTERVAL_MIN_MS &&
                 v <= STAGE_INTERVAL_MAX_MS)
            c.interval_ms = v;
        else
            return 1;
    }
    esp_err_t e = stage_app_set(&c);
    stage_app_snapshot(&s, NULL);
    printf("Configuration save: %s; cache_ready=%d preparing=%d\n", esp_err_to_name(e),
           s.cache_ready, s.preparing);
    return e != ESP_OK;
}
static int txcheck_cmd(int argc, char **argv) {
    (void)argc;
    (void)argv;
    stage_app_stop();
    vTaskDelay(pdMS_TO_TICKS(150));
    esp_err_t e = rf_transmitter_self_check();
    printf("TXCHECK DONE: %s\n", esp_err_to_name(e));
    return e != ESP_OK;
}
static int sniff_cmd(int argc, char **argv) {
    unsigned long wifi_ch = 4, secs = 30;
    if (argc >= 2 && (!number(argv[1], &wifi_ch) || wifi_ch > 13))
        return 1;
    if (argc >= 3 && (!number(argv[2], &secs) || secs < 1 || secs > 90))
        return 1;
    stage_app_stop();
    vTaskDelay(pdMS_TO_TICKS(150));
    uint32_t *best_raw = malloc(16128 * sizeof(uint32_t));
    bool best_static = false;
#if CONFIG_IDF_TARGET_ESP32C3
    if (!best_raw) {
        best_raw = (uint32_t *)0x3fca0000u;
        best_static = true;
    }
#endif
    if (!best_raw) {
        puts("SNIFF ERR_NO_MEM");
        return 1;
    }
    esp_err_t e = rf_receiver_init();
    if (e != ESP_OK) {
        if (!best_static)
            free(best_raw);
        printf("SNIFF init failed: %s\n", esp_err_to_name(e));
        return 1;
    }
    static const unsigned sweep_chs[] = {2, 4, 2, 4, 7, 9, 12};
    unsigned sweep_idx = 0;
    unsigned cur_ch = wifi_ch ? (unsigned)wifi_ch : sweep_chs[0];
    printf("SNIFF START wifi_ch=%u lo=%uMHz secs=%lu (0=sweep)\n", cur_ch, 2412 + (cur_ch - 1) * 5,
           secs);
    int64_t end = esp_timer_get_time() + (int64_t)secs * 1000000LL;
    int64_t last_yield = esp_timer_get_time(), next_hop = esp_timer_get_time() + 35000;
    uint32_t total = 0, best_score = 0;
    unsigned best_lo = 2412 + (cur_ch - 1) * 5;
    rf_rx_metrics_t best_m = {0};
    while (esp_timer_get_time() < end) {
        if (wifi_ch == 0 && esp_timer_get_time() >= next_hop) {
            sweep_idx = (sweep_idx + 1) % (sizeof(sweep_chs) / sizeof(sweep_chs[0]));
            cur_ch = sweep_chs[sweep_idx];
            next_hop = esp_timer_get_time() + 35000;
        }
        const uint32_t *raw = NULL;
        size_t count = 0;
        if (rf_receiver_capture(cur_ch, &raw, &count) == ESP_OK && count == 16128) {
            rf_rx_metrics_t m = rf_receiver_metrics();
            total++;
            /* Evaluate 63 windows of 256 samples (16 us each) to isolate single bursts
             * and measure 1-lag narrowband FSK coherence (rejecting Wi-Fi OFDM/DSSS). */
            uint32_t win_e[63];
            uint32_t min_e = 0xffffffffu, max_e = 0;
            unsigned peak_w = 0;
            for (unsigned w = 0; w < 63; w++) {
                const uint32_t *p = raw + w * 256;
                uint64_t s_e = 0;
                for (unsigned k = 0; k < 256; k += 2) {
                    uint32_t word = p[k];
                    int iv = (int)((word & 1023u) ^ 512u) - 512 - m.dc_i;
                    int qv = (int)(((word >> 10) & 1023u) ^ 512u) - 512 - m.dc_q;
                    s_e += (uint32_t)(iv * iv + qv * qv);
                }
                uint32_t e_avg = (uint32_t)(s_e / 128);
                win_e[w] = e_avg;
                if (e_avg < min_e)
                    min_e = e_avg;
                if (e_avg > max_e) {
                    max_e = e_avg;
                    peak_w = w;
                }
            }
            if (max_e > 8000 && max_e > (min_e + 64) * 6) {
                /* Find contiguous burst bounds around peak_w */
                unsigned w0 = peak_w, w1 = peak_w;
                uint32_t thr = max_e / 4;
                while (w0 > 0 && win_e[w0 - 1] > thr)
                    w0--;
                while (w1 + 1 < 63 && win_e[w1 + 1] > thr)
                    w1++;
                unsigned dur_us = (w1 - w0 + 1) * 16;
                /* Compute 1-lag autocorrelation dot + j*cross across interior of burst */
                unsigned s0 = w0 * 256 + 32, s1 = (w1 + 1) * 256 - 32;
                if (s1 > s0 + 64) {
                    int64_t dot = 0, cross = 0, pwr_sum = 0;
                    int pi = (int)((raw[s0] & 1023u) ^ 512u) - 512 - m.dc_i;
                    int pq = (int)(((raw[s0] >> 10) & 1023u) ^ 512u) - 512 - m.dc_q;
                    for (unsigned k = s0 + 1; k < s1; k++) {
                        uint32_t word = raw[k];
                        int ci = (int)((word & 1023u) ^ 512u) - 512 - m.dc_i;
                        int cq = (int)(((word >> 10) & 1023u) ^ 512u) - 512 - m.dc_q;
                        dot += (int64_t)ci * pi + (int64_t)cq * pq;
                        cross += (int64_t)cq * pi - (int64_t)ci * pq;
                        pwr_sum += (int64_t)ci * ci + (int64_t)cq * cq;
                        pi = ci;
                        pq = cq;
                    }
                    double mag = hypot((double)dot, (double)cross);
                    unsigned coh_pct = pwr_sum > 0 ? (unsigned)(mag * 100.0 / (double)pwr_sum) : 0;
                    /* C3/S3 RX dump words are (I, -Q), so negate phase slope for RF frequency. */
                    int32_t f_khz = -(int32_t)lrint(atan2((double)cross, (double)dot) * 16000.0 /
                                                    6.283185307179586);
                    unsigned lo_mhz = 2412 + (cur_ch - 1) * 5;
                    int32_t rf_khz = (int32_t)lo_mhz * 1000 + f_khz;
                    /* Narrowband GFSK has coh >= 80%, whereas Wi-Fi OFDM/DSSS is < 65% */
                    if (coh_pct >= 78) {
                        int32_t mod1000 = ((rf_khz % 1000) + 1000) % 1000;
                        bool bt_int_mhz = (mod1000 < 200 || mod1000 > 800);
                        bool on_ch08 = (rf_khz >= 2424200 && rf_khz <= 2424800 && dur_us >= 48);
                        uint32_t score = (uint32_t)(max_e > 350000 ? 350000 : max_e);
                        if (on_ch08)
                            score += 1000000u;
                        else if (!bt_int_mhz && dur_us >= 64 && dur_us <= 650)
                            score += 500000u;
                        else if (max_e > 160000 && dur_us >= 64 && dur_us <= 650)
                            score += 400000u;
                        printf("SNIFF FSK #%lu rf=%ldkHz(lo=%u) dur=%uus coh=%u%% max_e=%lu "
                               "clip=%lu score=%lu\n",
                               (unsigned long)total, (long)rf_khz, lo_mhz, dur_us, coh_pct,
                               (unsigned long)max_e, (unsigned long)m.clipped,
                               (unsigned long)score);
                        if (score > best_score) {
                            best_score = score;
                            best_m = m;
                            best_lo = lo_mhz;
                            memcpy(best_raw, raw, 16128 * sizeof(uint32_t));
                        }
                    }
                }
            }
        }
        int64_t now = esp_timer_get_time();
        if (now - last_yield >= 20000) {
            vTaskDelay(pdMS_TO_TICKS(2));
            last_yield = esp_timer_get_time();
        }
    }
    (void)rf_receiver_release();
    printf("SNIFF DONE captures=%lu best_score=%lu lo=%u peak=%lu clip=%lu\n", (unsigned long)total,
           (unsigned long)best_score, best_lo, (unsigned long)best_m.peak,
           (unsigned long)best_m.clipped);
    if (best_score > 0) {
        printf("RXIQ BEGIN rate=16000000 count=16128 lo=%u score=%lu precision=10\n", best_lo,
               (unsigned long)best_score);
        for (unsigned i = 0; i < 16128; i += 32) {
            char line[192];
            int used = snprintf(line, sizeof(line), "RXIQ %05u ", i);
            for (unsigned j = 0; j < 32; j++) {
                uint32_t word = best_raw[i + j] & 0xfffffu;
                used += snprintf(line + used, sizeof(line) - used, "%05lx", (unsigned long)word);
            }
            puts(line);
        }
        puts("RXIQ END");
    }
    if (!best_static)
        free(best_raw);
    return 0;
}
static int json_cmd(int argc, char **argv) {
    (void)argc;
    (void)argv;
    char st[512], tg[768];
    remote_ctrl_status_json(st, sizeof(st));
    remote_ctrl_targets_json(tg, sizeof(tg));
    printf("@STATE %s\n@TARGETS %s\n", st, tg);
    return 0;
}
static int forward_remote_cmd(int argc, char **argv) {
    char line[96] = {0}, reply[32] = {0};
    size_t used = 0;
    for (int i = 0; i < argc && used + 2 < sizeof(line); i++) {
        int w = snprintf(line + used, sizeof(line) - used, "%s%s", i ? " " : "", argv[i]);
        if (w > 0)
            used += (size_t)w;
    }
    esp_err_t e = remote_ctrl_exec(line, reply, sizeof(reply));
    printf("@ACK %s %s\n", argv[0], reply);
    return e != ESP_OK;
}
void app_main(void) {
    ESP_ERROR_CHECK(stage_board_power_init());
    setvbuf(stdout, NULL, _IONBF, 0);
    esp_log_level_set("phy", ESP_LOG_WARN);
    esp_chip_info_t chip;
    esp_chip_info(&chip);
    uint32_t size = 0;
    esp_err_t e = esp_flash_get_size(NULL, &size);
#if CONFIG_IDF_TARGET_ESP32C3
    const uint32_t min_flash = 4 * 1024 * 1024;
    const char *chip_name = "ESP32-C3";
#else
    const uint32_t min_flash = 8 * 1024 * 1024;
    const char *chip_name = "ESP32-S3";
#endif
    bool flash_ok = e == ESP_OK && size >= min_flash;
    printf("Godox-Trigger %s; %s rev %u cores %u; physical flash %lu bytes (%s)\n",
           esp_app_get_description()->version, chip_name, chip.revision, chip.cores,
           (unsigned long)size, esp_err_to_name(e));
    printf("Boot diagnostics: reset=%s; status JSON diag=1\n", remote_ctrl_reset_reason());
    puts("Boot RF uninitialized/stopped. BLE + USB Serial + Hotshoe(GPIO4) ready.");
    e = nvs_flash_init();
    if (e == ESP_ERR_NVS_NO_FREE_PAGES || e == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_LOGW("main", "NVS init %s; erasing NVS partition", esp_err_to_name(e));
        if (nvs_flash_erase() == ESP_OK)
            e = nvs_flash_init();
    }
    if (e != ESP_OK)
        ESP_LOGE("main", "NVS init failed: %s", esp_err_to_name(e));
    e = esp_event_loop_create_default();
    if (e != ESP_OK && e != ESP_ERR_INVALID_STATE)
        ESP_LOGE("main", "Event loop: %s", esp_err_to_name(e));
    ESP_ERROR_CHECK(stage_app_init(flash_ok));
    e = remote_ctrl_init();
    if (e != ESP_OK)
        ESP_LOGE("main", "Remote/BLE init failed: %s; USB serial still active", esp_err_to_name(e));
    esp_console_repl_t *repl;
    esp_console_repl_config_t rc = ESP_CONSOLE_REPL_CONFIG_DEFAULT();
    rc.prompt = "godox>";
    rc.task_stack_size = 6144;
    rc.task_core_id = 0;
    esp_console_dev_usb_serial_jtag_config_t usb = ESP_CONSOLE_DEV_USB_SERIAL_JTAG_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_console_new_repl_usb_serial_jtag(&usb, &rc, &repl));
    static const esp_console_cmd_t commands[] = {
        {.command = "txcheck",
         .help = "C3 internal RF loopback DAC SRAM mux check",
         .func = txcheck_cmd},
        {.command = "sniff",
         .help = "sniff [wifi_ch 1..13] [secs]: fast FSK burst sniffer + IQ dump",
         .func = sniff_cmd},
        {.command = "json", .help = "Export compact JSON status and targets", .func = json_cmd},
        {.command = "single", .help = "Run single-target sequence", .func = forward_remote_cmd},
        {.command = "once", .help = "Fire one cached TEST flash", .func = forward_remote_cmd},
        {.command = "joint", .help = "Run joint multi-target sequence", .func = forward_remote_cmd},
        {.command = "jset",
         .help = "Set joint group/power/count/interval",
         .hint = "FIELD VALUE",
         .func = forward_remote_cmd},
        {.command = "tadd",
         .help = "Add joint target: tadd <ch 1..32> <id OFF|0..99>",
         .func = forward_remote_cmd},
        {.command = "tdel", .help = "Remove joint target by 0-based index", .func = forward_remote_cmd},
        {.command = "tclear", .help = "Clear all joint targets", .func = forward_remote_cmd},
        {.command = "arm",
         .help = "Arm camera hotshoe X-Sync (GPIO4->GND <2ms TEST + PREPARE keepalive)",
         .func = forward_remote_cmd},
        {.command = "shot",
         .help = "Instant <2ms pure-TEST flash while armed",
         .func = forward_remote_cmd},
        {.command = "s", .help = "Short alias for shot", .func = forward_remote_cmd},
        {.command = "bshot", .help = "Fast single BLE/wireless sync shot", .func = forward_remote_cmd},
        {.command = "probe",
         .help = "probe <ch 1..32> [id OFF|0..99]: active RX flash discovery shot",
         .func = forward_remote_cmd},
        {.command = "prange",
         .help = "prange <ch 1..32> <id_lo 0..99> <id_hi 0..99>: multi-ID burst probe",
         .func = forward_remote_cmd},
        {.command = "sync", .help = "Push group/power to flash screen without firing", .func = forward_remote_cmd},
        {.command = "disarm",
         .help = "Send UNPREPARE, release RF, and resume BLE",
         .func = forward_remote_cmd},
        {.command = "scan",
         .help = "scan [Godox CH 0..32] [secs]: fixed or sweep, max 120s; stop cancels",
         .func = forward_remote_cmd},
        {.command = "bscan",
         .help = "bscan [Godox CH 0..32] [secs]: BLE auto-stop scan (default 18s)",
         .func = forward_remote_cmd},
        {.command = "rx_dump",
         .help = "Export retained raw IQ after scanning stops",
         .func = rx_dump_cmd},
        {.command = "status",
         .help = "Show stage configuration and last result",
         .func = status_cmd},
        {.command = "plan", .help = "Print stage sequence without RF", .func = plan_cmd},
        {.command = "prepare",
         .help = "Recheck/rebuild wave cache without transmitting",
         .func = prepare_cmd},
        {.command = "set",
         .help = "Set stage ch/group/id/power/count/interval",
         .hint = "FIELD VALUE",
         .func = set_cmd},
        {.command = "stage", .help = "Run finite stage sequence (same as BOOT)", .func = stage_cmd},
        {.command = "dryrun",
         .help = "Legacy test dryrun [test_gap_ms]",
         .hint = "[test_gap_ms]",
         .func = dryrun_cmd},
        {.command = "fire",
         .help = "Legacy two-TEST diagnostic [test_gap_ms]",
         .hint = "[test_gap_ms]",
         .func = fire_cmd},
        {.command = "stop", .help = "Cancel either sequence and close RF", .func = stop_cmd}};
    for (unsigned i = 0; i < sizeof(commands) / sizeof(commands[0]); i++)
        ESP_ERROR_CHECK(esp_console_cmd_register(&commands[i]));
    ESP_ERROR_CHECK(esp_console_start_repl(repl));
#if CONFIG_STAGE_UI_ENABLED
    e = stage_board_start();
    if (e != ESP_OK)
        ESP_LOGE("main", "Touch screen startup: %s; use serial console", esp_err_to_name(e));
#endif
}
