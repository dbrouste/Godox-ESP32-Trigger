/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "godox_tx.h"
#include "godox_protocol.h"
#include "godox_dsp.h"
#include "iq_tx.h"
#include <math.h>
#include <stdio.h>
#include <inttypes.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static unsigned channel = GODOX_TX_DEFAULT_CHANNEL, netid, group = 1, power_stop = 7;
static bool active;
static int32_t correction_hz = GODOX_TX_DEFAULT_CORRECTION_HZ;
static unsigned fire_mode = GODOX_TX_DEFAULT_FIRE_MODE, prepare_gap_ms = GODOX_TX_DEFAULT_PREPARE_GAP_MS;
static unsigned test_repeats = GODOX_TX_DEFAULT_TEST_REPEATS, test_gap_us = GODOX_TX_DEFAULT_TEST_GAP_US;
/* Reserved by the C3 backend, excluded from both heap and linker allocations.
 * DSP scratch uses the preceding bank area; output is the playback buffer. */
static uint32_t *const waveform = (uint32_t *)0x3fcb0000u;

esp_err_t godox_tx_set_dsp(unsigned profile, unsigned scale) {
    if (active) return ESP_ERR_INVALID_STATE;
    return godox_dsp_set_profile(profile, scale) ? ESP_OK : ESP_ERR_INVALID_ARG;
}
esp_err_t godox_tx_configure(unsigned ch, unsigned id, unsigned g, unsigned p) {
    if (ch < 1 || ch > 32 || id > 99 || g > 5 || p > 7)
        return ESP_ERR_INVALID_ARG;
    if (active) return ESP_ERR_INVALID_STATE;
    channel = ch; netid = id; group = g; power_stop = p;
    return ESP_OK;
}
esp_err_t godox_tx_set_diagnostics(int32_t correction, unsigned mode, unsigned gap_ms) {
    if (correction < -250000 || correction > 250000 || mode > 2 || gap_ms > 1000)
        return ESP_ERR_INVALID_ARG;
    if (active) return ESP_ERR_INVALID_STATE;
    correction_hz = correction; fire_mode = mode; prepare_gap_ms = gap_ms;
    return ESP_OK;
}
esp_err_t godox_tx_set_test_repeats(unsigned repeats, unsigned gap_us) {
    if (repeats < 1 || repeats > 3 || gap_us > 5000) return ESP_ERR_INVALID_ARG;
    if (active) return ESP_ERR_INVALID_STATE;
    test_repeats = repeats; test_gap_us = gap_us;
    return ESP_OK;
}
static esp_err_t begin_wifi(unsigned wifi) {
    if (active) return ESP_ERR_INVALID_STATE;
    const iq_tx_config_t cfg = {.channel = wifi, .rf_backoff_qdb = 12};
    esp_err_t e = iq_tx_init(&cfg);
    if (e != ESP_OK) return e;
    active = true;
    return iq_tx_set_sample_rate(40000000);
}
static esp_err_t begin(unsigned ch, int32_t *offset) {
    uint32_t hz;
    unsigned wifi;
    if (active) return ESP_ERR_INVALID_STATE;
    if (!godox_channel_plan(ch, &hz, &wifi, offset)) return ESP_ERR_INVALID_ARG;
    return begin_wifi(wifi);
}
static esp_err_t transmit(const uint8_t *bits, size_t count, int32_t offset, bool is_test) {
    uint32_t window, elapsed;
    if (!godox_dsp_generate_corrected(bits, count, offset, correction_hz, waveform, &window))
        return ESP_FAIL;
    esp_err_t e = iq_tx_load(waveform, GODOX_DSP_WORDS);
    if (e != ESP_OK) return e;
    return is_test ? iq_tx_play_bounded_repeated(window, test_repeats, test_gap_us, &elapsed)
                   : iq_tx_play_bounded(window, &elapsed);
}
esp_err_t godox_tx_release(void) {
    if (!active) return ESP_OK;
    esp_err_t e = iq_tx_deinit();
    if (e == ESP_OK) active = false;
    return e;
}
static esp_err_t finish(esp_err_t e) {
    esp_err_t cleanup = godox_tx_release();
    return e == ESP_OK ? cleanup : e;
}
esp_err_t godox_tx_rf_frame(bool prepare, int32_t correction) {
    if (correction < -250000 || correction > 250000) return ESP_ERR_INVALID_ARG;
    if (active) return ESP_ERR_INVALID_STATE;
    int32_t offset;
    esp_err_t e = begin(1, &offset);
    if (e != ESP_OK) return finish(e);
    uint8_t bytes[GODOX_FRAME_BYTES], bits[GODOX_FRAME_BITS];
    uint32_t window, elapsed;
    if (!godox_short_frame(0, prepare ? GODOX_PREPARE : GODOX_TEST, bytes, bits) ||
        !godox_dsp_generate_corrected(bits, sizeof(bits), offset, correction, waveform, &window))
        return finish(ESP_FAIL);
    e = iq_tx_load(waveform, GODOX_DSP_WORDS);
    if (e == ESP_OK) e = iq_tx_play_bounded_repeated(window, 1, 0, &elapsed);
    return finish(e);
}
static esp_err_t probe_channel(unsigned wifi, unsigned mode, unsigned scale,
                               uint32_t window_us, bool trace) {
    esp_err_t e = begin_wifi(wifi);
    if (e != ESP_OK) return finish(e);
    if (mode == 0) return finish(iq_tx_probe_prepare());
    /* Integer MHz offsets have an exact 40-sample period at 40 MS/s.
     * Generate once, then reuse; no phase discontinuity within the burst. */
    const int offsets[] = {0, 0, 0, 1, 2, -1};
    uint32_t cycle[40];
    for (unsigned n = 0; n < 40; ++n) {
        double phase = 6.283185307179586 * offsets[mode] * n / 40.0;
        int16_t i = mode == 1 ? 0 : (int16_t)lrint(scale * cos(phase));
        int16_t q = mode == 1 ? 0 : (int16_t)lrint(scale * sin(phase));
        cycle[n] = iq_tx_pack(i, q);
    }
    /* 15360 = 384 complete 40-sample periods, and 60*256 words.
     * No phase jump at the loop boundary; within the RF SRAM aperture. */
    const unsigned tone_words = 15360;
    for (unsigned n = 0; n < tone_words; ++n)
        waveform[n] = cycle[n % 40];
    e = iq_tx_load(waveform, tone_words);
    if (trace && e == ESP_OK) {
        /* RF SRAM is still CPU-owned. Check all actual packed words. */
        volatile const uint32_t *actual = waveform;
        unsigned mismatches = 0;
        uint32_t hash = 2166136261u;
        for (unsigned n = 0; n < tone_words; ++n) {
            uint32_t w = actual[n];
            if (w != cycle[n % 40]) ++mismatches;
            hash = (hash ^ w) * 16777619u;
        }
        printf("SRAM addr=0x3fcb0000 words=%u mismatch=%u hash=%08" PRIx32 "\n",
               tone_words, mismatches, hash);
        printf("SRAM first=%08" PRIx32 ",%08" PRIx32 ",%08" PRIx32 ",%08" PRIx32 "\n",
               actual[0], actual[1], actual[2], actual[3]);
        if (mismatches) return finish(ESP_FAIL);
    }
    uint32_t elapsed;
    if (e == ESP_OK) e = iq_tx_probe_play(window_us, &elapsed);
    return finish(e);
}

esp_err_t godox_tx_rf_probe_channel(unsigned wifi, unsigned mode, unsigned scale,
                                    uint32_t window_us, bool trace) {
    if (wifi < 1 || wifi > 11 || mode > 5 || scale < 1 || scale > 384 ||
        window_us < 380 || window_us > 20000) return ESP_ERR_INVALID_ARG;
    if (active) return ESP_ERR_INVALID_STATE;
    if (trace) iq_tx_probe_trace(true);
    esp_err_t e = probe_channel(wifi, mode, scale, window_us, trace);
    if (trace) iq_tx_probe_trace(false);
    return e;
}
esp_err_t godox_tx_rf_probe_long(unsigned mode, unsigned scale, uint32_t window_us) {
    return godox_tx_rf_probe_channel(1, mode, scale, window_us, false);
}
esp_err_t godox_tx_rf_probe(unsigned mode, unsigned scale) {
    return godox_tx_rf_probe_long(mode, scale, 380);
}

esp_err_t godox_tx_fire(void) {
    int32_t offset;
    esp_err_t e = begin(channel, &offset);
    if (e != ESP_OK) return finish(e);
    const godox_command_t commands[] = {GODOX_PREPARE, GODOX_TEST, GODOX_TEST,
                                       GODOX_UNPREPARE, GODOX_UNPREPARE};
    const unsigned gaps[] = {prepare_gap_ms, 2, 20, 2, 0};
    unsigned start = fire_mode == 1 ? 1 : 0;
    unsigned end = fire_mode == 0 ? 5 : 2;
    for (unsigned k = start; k < end && e == ESP_OK; k++) {
        uint8_t bytes[GODOX_FRAME_BYTES], bits[GODOX_FRAME_BITS];
        if (!godox_short_frame(netid, commands[k], bytes, bits)) { e = ESP_FAIL; break; }
        e = transmit(bits, sizeof(bits), offset, commands[k] == GODOX_TEST);
        if (e == ESP_OK && k + 1 < end && gaps[k]) vTaskDelay(pdMS_TO_TICKS(gaps[k]));
    }
    return finish(e);
}
esp_err_t godox_tx_sync_power(void) {
    int32_t offset;
    esp_err_t e = begin(channel, &offset);
    if (e != ESP_OK) return finish(e);
    /* Same property keys as stage_cache_plan: manual mode, then attenuation. */
    for (unsigned g = group ? group : 1; g <= (group ? group : 5) && e == ESP_OK; g++) {
        for (unsigned k = 0; k < 2 && e == ESP_OK; k++) {
            uint8_t bytes[GODOX_PROPERTY_BYTES], bits[GODOX_PROPERTY_BITS];
            if (!godox_property_frame(netid, g, k ? 0xbc : 0xb1,
                                      k ? power_stop * 10 : 1, bytes, bits)) {
                e = ESP_FAIL; break;
            }
            e = transmit(bits, sizeof(bits), offset, false);
            if (e == ESP_OK) vTaskDelay(pdMS_TO_TICKS(20));
        }
    }
    return finish(e);
}
