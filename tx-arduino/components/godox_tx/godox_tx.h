/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include "esp_err.h"
#include <stdint.h>
#include <stdbool.h>
#ifdef __cplusplus
extern "C" {
#endif
/* Single caller, task context only. ID 0 means OFF; group 0 means ALL.
 * power_stop=0 is 1/1, 7 is 1/128. Configuration is RAM-only. */
enum {
    GODOX_TX_DEFAULT_CHANNEL = 1,
    GODOX_TX_DEFAULT_PROFILE = 3,
    GODOX_TX_DEFAULT_SCALE = 48,
    GODOX_TX_DEFAULT_CORRECTION_HZ = 0,
    GODOX_TX_DEFAULT_FIRE_MODE = 1,
    GODOX_TX_DEFAULT_PREPARE_GAP_MS = 20,
    GODOX_TX_DEFAULT_TEST_REPEATS = 1,
    GODOX_TX_DEFAULT_TEST_GAP_US = 900
};
esp_err_t godox_tx_set_dsp(unsigned profile, unsigned scale);
esp_err_t godox_tx_configure(unsigned channel, unsigned id, unsigned group, unsigned power_stop);
/* mode 0: original sequence; 1: TEST only; 2: PREPARE then TEST.
 * gap_ms is the pause between PREPARE and TEST. */
esp_err_t godox_tx_set_diagnostics(int32_t correction_hz, unsigned mode, unsigned gap_ms);
/* Only TEST bursts are affected; PREPARE, UNPREPARE and power retain 3 copies. */
esp_err_t godox_tx_set_test_repeats(unsigned repeats, unsigned gap_us);
/* RF lab only: CH01 (2413 MHz nominal), ID OFF, one physical copy.
 * Does not change normal trigger configuration. */
esp_err_t godox_tx_rf_frame(bool prepare, int32_t correction_hz);
/* RF lab, fixed LO 2412 MHz: 0 prep/no PLAY, 1 zero, 2 DC,
 * 3 +1 MHz, 4 +2 MHz, 5 -1 MHz. One bounded burst. */
esp_err_t godox_tx_rf_probe(unsigned mode, unsigned scale);
esp_err_t godox_tx_rf_probe_long(unsigned mode, unsigned scale, uint32_t window_us);
/* Direct Wi-Fi channel 1..11, independent of Godox channel plan. */
esp_err_t godox_tx_rf_probe_channel(unsigned wifi, unsigned mode, unsigned scale,
                                    uint32_t window_us, bool trace);
esp_err_t godox_tx_fire(void);
esp_err_t godox_tx_sync_power(void);
esp_err_t godox_tx_release(void);
#ifdef __cplusplus
}
#endif
