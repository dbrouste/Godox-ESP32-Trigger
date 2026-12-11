"""Compile the actual TX-only coordinator with a recording RF/DSP backend."""
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]

HARNESS = r'''
#include <assert.h>
#include <string.h>
#include "godox_tx.h"
#include "godox_protocol.h"
#include "godox_dsp.h"
#include "iq_tx.h"
#include "freertos/task.h"
static unsigned calls, loaded, sent, cleanups, fail_at, fail_rate, fail_cleanup;
static unsigned expected_id = 99, selected_profile, selected_scale;
bool godox_dsp_set_profile(unsigned profile, unsigned scale) {
    if (profile > 3 || scale < 1 || scale > 384) return false;
    selected_profile = profile; selected_scale = scale; return true;
}
static unsigned wifi, delays, keys[16], values[16], groups[16], commands[16], copies[16], gaps_us[16];
static int32_t offset_seen, correction_seen;
static uint8_t pending[97];
static size_t pending_count;
static unsigned octet(const uint8_t *b) {
    unsigned x = 0; for (unsigned i = 0; i < 8; i++) x = (x << 1) | b[i]; return x;
}
static void reset(void) {
    calls = loaded = sent = cleanups = fail_at = fail_rate = fail_cleanup = delays = 0;
    memset(commands, 0, sizeof commands);
}
void iq_tx_probe_trace(bool enable) { (void)enable; }
esp_err_t iq_tx_probe_prepare(void) { return ESP_OK; }
esp_err_t iq_tx_probe_play(uint32_t window, uint32_t *elapsed) {
    assert(window >= 380 && window <= 20000);
    *elapsed = window; return ESP_OK;
}
esp_err_t iq_tx_init(const iq_tx_config_t *c) { wifi = c->channel; calls++; return ESP_OK; }
esp_err_t iq_tx_set_sample_rate(uint32_t rate) {
    assert(rate == 40000000); return fail_rate ? ESP_FAIL : ESP_OK;
}
esp_err_t iq_tx_deinit(void) { cleanups++; return fail_cleanup ? ESP_FAIL : ESP_OK; }
bool godox_dsp_generate_corrected(const uint8_t *bits, size_t n, int32_t off, int32_t correction,
                         uint32_t words[GODOX_DSP_WORDS], uint32_t *window) {
    (void)words;
    assert(n == 81 || n == 97);
    memcpy(pending, bits, n); pending_count = n;
    offset_seen = off; correction_seen = correction; *window = n == 81 ? 380 : 398; return true;
}
esp_err_t iq_tx_load(const uint32_t *w, size_t count) {
    (void)w; assert(count == 16128); loaded++;
    return loaded == fail_at ? ESP_FAIL : ESP_OK;
}
esp_err_t iq_tx_play_bounded(uint32_t window, uint32_t *elapsed) {
    assert(window == (pending_count == 81 ? 380 : 398));
    assert(octet(pending) == 0xaa);
    unsigned encoded = 50024 / (expected_id + 1);
    assert(octet(pending + 32) == (encoded >> 8));
    assert(octet(pending + 40) == (encoded & 255));
    copies[sent] = 3; gaps_us[sent] = 900;
    commands[sent] = octet(pending + 72);
    if (pending_count == 97) {
        groups[sent] = octet(pending + 72);
        keys[sent] = octet(pending + 80);
        values[sent] = octet(pending + 88);
    }
    sent++; *elapsed = window; return ESP_OK;
}
esp_err_t iq_tx_play_bounded_repeated(uint32_t window, unsigned reps, uint32_t gap, uint32_t *elapsed) {
    assert(pending_count == 81 && (octet(pending + 72) == 9 || octet(pending + 72) == 0x11));
    esp_err_t e = iq_tx_play_bounded(window, elapsed);
    if (e == ESP_OK) { copies[sent-1] = reps; gaps_us[sent-1] = gap; }
    return e;
}
void vTaskDelay(TickType_t ticks) { delays += ticks; }
int main(void) {
    /* Cold-start settings must match the successful MF12 test. */
    expected_id = 0;
    reset(); assert(godox_tx_fire() == ESP_OK);
    assert(wifi == 1 && offset_seen == 1000000 && correction_seen == 0);
    assert(sent == 1 && copies[0] == 1 && commands[0] == 9 && delays == 0);
    reset(); assert(godox_tx_sync_power() == ESP_OK);
    assert(sent == 2 && groups[0] == 0x0a && keys[0] == 0xb1 && values[0] == 1);
    assert(keys[1] == 0xbc && values[1] == 70 && correction_seen == 0);
    /* Legacy mode remains explicitly selectable for comparison. */
    expected_id = 99;
    assert(godox_tx_set_diagnostics(-77000, 0, 20) == ESP_OK);
    assert(godox_tx_set_test_repeats(3, 900) == ESP_OK);
    assert(godox_tx_set_dsp(3, 384) == ESP_OK && selected_profile == 3 && selected_scale == 384);
    assert(godox_tx_set_dsp(4, 48) == ESP_ERR_INVALID_ARG);
    assert(godox_tx_set_dsp(0, 48) == ESP_OK);
    assert(godox_tx_configure(0, 99, 1, 7) == ESP_ERR_INVALID_ARG);
    assert(godox_tx_configure(33, 99, 1, 7) == ESP_ERR_INVALID_ARG);
    assert(godox_tx_configure(8, 100, 1, 7) == ESP_ERR_INVALID_ARG);
    assert(godox_tx_configure(8, 99, 6, 7) == ESP_ERR_INVALID_ARG);
    assert(godox_tx_configure(8, 99, 1, 8) == ESP_ERR_INVALID_ARG);
    for (unsigned ch = 1; ch <= 32; ch++) {
        reset(); assert(godox_tx_configure(ch, 99, 1, 7) == ESP_OK);
        assert(godox_tx_fire() == ESP_OK);
        uint32_t hz; unsigned expected_wifi; int32_t expected_offset;
        assert(godox_channel_plan(ch, &hz, &expected_wifi, &expected_offset));
        assert(wifi == expected_wifi && offset_seen == expected_offset);
        assert(sent == 5 && cleanups == 1 && delays == 44 && correction_seen == -77000);
        unsigned expected[] = {0x11, 0x09, 0x09, 0x21, 0x21};
        assert(!memcmp(commands, expected, sizeof expected));
    }
    reset(); assert(godox_tx_set_diagnostics(250001, 0, 20) == ESP_ERR_INVALID_ARG);
    assert(godox_tx_set_diagnostics(0, 3, 20) == ESP_ERR_INVALID_ARG);
    assert(godox_tx_set_diagnostics(0, 2, 1001) == ESP_ERR_INVALID_ARG);
    assert(godox_tx_set_diagnostics(150000, 1, 0) == ESP_OK);
    assert(godox_tx_fire() == ESP_OK && sent == 1 && commands[0] == 9 && delays == 0);
    assert(correction_seen == 150000);
    reset(); assert(godox_tx_set_diagnostics(-200000, 2, 80) == ESP_OK);
    assert(godox_tx_fire() == ESP_OK && sent == 2 && commands[0] == 0x11 && commands[1] == 9);
    assert(delays == 80 && correction_seen == -200000);
    assert(godox_tx_set_test_repeats(0, 900) == ESP_ERR_INVALID_ARG);
    assert(godox_tx_set_test_repeats(4, 900) == ESP_ERR_INVALID_ARG);
    assert(godox_tx_set_test_repeats(2, 5001) == ESP_ERR_INVALID_ARG);
    for (unsigned rep = 1; rep <= 3; ++rep) {
        reset(); assert(godox_tx_set_test_repeats(rep, 900) == ESP_OK);
        assert(godox_tx_set_diagnostics(0, 1, 0) == ESP_OK);
        assert(godox_tx_fire() == ESP_OK && sent == 1 && copies[0] == rep);
        reset(); assert(godox_tx_set_diagnostics(0, 2, 20) == ESP_OK);
        assert(godox_tx_fire() == ESP_OK && sent == 2 && copies[0] == 3 && copies[1] == rep);
    }
    reset(); assert(godox_tx_set_test_repeats(1, 1234) == ESP_OK);
    assert(godox_tx_set_diagnostics(-77000, 0, 20) == ESP_OK);
    assert(godox_tx_fire() == ESP_OK && sent == 5);
    assert(copies[0] == 3 && copies[1] == 1 && copies[2] == 1 && copies[3] == 3 && copies[4] == 3);
    assert(gaps_us[1] == 1234 && gaps_us[0] == 900);
    reset(); assert(godox_tx_sync_power() == ESP_OK && copies[0] == 3 && copies[1] == 3);
    assert(godox_tx_set_test_repeats(3, 900) == ESP_OK);
    reset(); assert(godox_tx_configure(8, 99, 0, 7) == ESP_OK);
    assert(godox_tx_sync_power() == ESP_OK && sent == 10 && cleanups == 1);
    for (unsigned i = 0; i < 10; i++) {
        assert(groups[i] == 0x0a + i / 2);
        assert(keys[i] == (i % 2 ? 0xbc : 0xb1));
        assert(values[i] == (i % 2 ? 70 : 1));
    }
    for (unsigned g = 1; g <= 5; g++) for (unsigned p = 0; p <= 7; p++) {
        reset(); assert(godox_tx_configure(8, 99, g, p) == ESP_OK);
        assert(godox_tx_sync_power() == ESP_OK && sent == 2);
        assert(groups[0] == 0x09 + g && values[1] == p * 10);
    }
    reset(); expected_id = 0;
    assert(godox_tx_rf_frame(false, 250001) == ESP_ERR_INVALID_ARG && calls == 0);
    assert(godox_tx_rf_frame(false, 0) == ESP_OK);
    assert(wifi == 1 && offset_seen == 1000000 && correction_seen == 0);
    assert(sent == 1 && copies[0] == 1 && commands[0] == 9 && cleanups == 1);
    reset(); assert(godox_tx_rf_frame(true, -20000) == ESP_OK);
    assert(sent == 1 && copies[0] == 1 && commands[0] == 0x11 && correction_seen == -20000);
    reset(); fail_at = 1; assert(godox_tx_rf_frame(false, 0) == ESP_FAIL);
    assert(sent == 0 && cleanups == 1);
    reset(); expected_id = 99;
    assert(godox_tx_fire() == ESP_OK && sent == 5 && correction_seen == -77000);
    assert(copies[0] == 3 && copies[1] == 3);
    for (unsigned n = 1; n <= 5; n++) {
        reset(); fail_at = n;
        assert(godox_tx_fire() == ESP_FAIL && sent == n - 1 && cleanups == 1);
        reset(); assert(godox_tx_fire() == ESP_OK); // retry after clean failure
    }
    reset(); fail_rate = 1;
    assert(godox_tx_fire() == ESP_FAIL && sent == 0 && cleanups == 1);
    reset(); fail_cleanup = 1;
    assert(godox_tx_fire() == ESP_FAIL);
    assert(godox_tx_configure(8, 99, 1, 7) == ESP_ERR_INVALID_STATE);
    fail_cleanup = 0; assert(godox_tx_release() == ESP_OK);
    assert(godox_tx_configure(8, 99, 1, 7) == ESP_OK);
    return 0;
}
'''

class TxArduinoTests(unittest.TestCase):
    def test_transmission_and_failure_recovery(self):
        with tempfile.TemporaryDirectory() as temp:
            source = Path(temp) / 'harness.c'
            source.write_text(HARNESS)
            binary = Path(temp) / 'test'
            subprocess.run([
                'gcc', '-std=c11', '-Wall', '-Wextra', '-Werror',
                '-fsanitize=undefined', '-fno-sanitize-recover=all',
                '-I' + str(ROOT / 'tx-arduino/components/godox_tx'),
                '-I' + str(ROOT / 'components/godox_protocol/include'),
                '-I' + str(ROOT / 'components/godox_waveform/include'),
                '-I' + str(ROOT / 'third_party/esp32_iq_tx/firmware/include'),
                '-I' + str(ROOT / 'tests/host/include'),
                '-I' + str(ROOT / 'tests/host/pipeline_include'),
                str(source), str(ROOT / 'tx-arduino/components/godox_tx/godox_tx.c'),
                str(ROOT / 'components/godox_protocol/godox_protocol.c'),
                '-lm', '-o', str(binary),
            ], check=True)
            subprocess.run([str(binary)], check=True)

if __name__ == '__main__':
    unittest.main()
