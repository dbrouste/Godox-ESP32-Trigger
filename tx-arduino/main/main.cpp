/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <Arduino.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "godox_tx.h"
#include "rf_reference.h"
#include "bench_feedback.h"

static constexpr unsigned TRIGGER_BUTTON_PIN = 9;
static char line[96];
static size_t used;
static bool overflow;
static bool stable = true, previous = true;
static uint32_t changed;
static unsigned dsp_profile, dsp_scale = GODOX_TX_DEFAULT_SCALE;
static void dsp_status() {
    Serial.printf("DSP %c scale=%u%s\n", 'A' + dsp_profile, dsp_scale,
                  (dsp_profile & 1u) ? " (active)" : " (inactive)");
}
static void dsp_select(unsigned profile, unsigned scale) {
    esp_err_t e = godox_tx_set_dsp(profile, scale);
    if (e == ESP_OK) { dsp_profile = profile; dsp_scale = scale; dsp_status(); }
    else Serial.println(esp_err_to_name(e));
}
static void result(esp_err_t e) { Serial.println(esp_err_to_name(e)); }
static void scan(unsigned id, unsigned power) {
    Serial.println("Scan channels 1..32 / groups 1..5");
    for (unsigned ch = 1; ch <= 32; ch++) {
        for (unsigned group = 1; group <= 5; group++) {
            esp_err_t e = godox_tx_configure(ch, id, group, power);
            if (e == ESP_OK) e = godox_tx_sync_power();
            if (e == ESP_OK) e = godox_tx_fire();
            Serial.printf("CH%u G%u : %s\n", ch, group, esp_err_to_name(e));
            if (e != ESP_OK) return;
        }
    }
    Serial.println("Scan termine");
}
static void rapid(unsigned count) {
    Serial.printf("Rapid fire : %u\n", count);
    for (unsigned n = 0; n < count; n++) {
        esp_err_t e = godox_tx_fire();
        if (e != ESP_OK) {
            Serial.printf("Stop after %u/%u: %s\n", n, count, esp_err_to_name(e));
            return;
        }
    }
    Serial.println("Rapid fire termine");
}
/* BOOT aborts the sweep; consume the press so loop() does not fire again. */
static bool abort_probe() {
    if (digitalRead(TRIGGER_BUTTON_PIN) == LOW) {
        stable = previous = false; changed = millis();
        Serial.println("Diagnostic aborted (BOOT)");
        return true;
    }
    return false;
}
static bool probe_pause(unsigned ms) {
    for (unsigned t = 0; t < ms; t += 20) {
        if (abort_probe()) return false;
        delay(20);
    }
    return !abort_probe();
}
/* Cycle five manual power levels: up to two missed commands cannot
 * leave the display at the next requested value. The phase rotates between
 * coarse frequency blocks so power and trigger mode are not coupled. */
static unsigned diagnostic_power(unsigned initial, unsigned index, unsigned phase = 0) {
    return 7 - ((7 - initial + index + phase) % 5);
}
static esp_err_t diagnostic_case(unsigned ch, unsigned id, unsigned group,
                                 unsigned power, int corr, unsigned mode,
                                 unsigned gap, unsigned n, unsigned total,
                                 bool &cancelled) {
    if (abort_probe()) { cancelled = true; return ESP_OK; }
    Serial.printf("-----------------------------------------CASE %02u/%u corr=%+d kHz mode=%u gap=%u ms power=1/%u\n",
                  n, total, corr, mode, gap, 1u << power);
    esp_err_t e = godox_tx_configure(ch, id, group, power);
    if (e == ESP_OK) e = godox_tx_set_diagnostics(corr * 1000, mode, gap);
    if (e != ESP_OK) { result(e); return e; }
    Serial.printf("SYNC 1/%u : ", 1u << power);
    e = godox_tx_sync_power();
    result(e);
    if (e != ESP_OK) return e;
    // Give the operator time to read the LCD before the TEST emission.
    if (!probe_pause(1000)) { cancelled = true; return ESP_OK; }
    Serial.print("TEST : ");
    e = godox_tx_fire();
    result(e);
    if (e == ESP_OK && !probe_pause(1500)) cancelled = true;
    return e;
}
static void finish_diagnostic(unsigned ch, unsigned id, unsigned group, unsigned power,
                              esp_err_t e, bool cancelled, unsigned n) {
    esp_err_t restore = godox_tx_set_diagnostics(GODOX_TX_DEFAULT_CORRECTION_HZ, GODOX_TX_DEFAULT_FIRE_MODE, GODOX_TX_DEFAULT_PREPARE_GAP_MS);
    if (restore == ESP_OK) restore = godox_tx_configure(ch, id, group, power);
    Serial.printf("DIAG %s after %u cases; defaults restored: %s\n",
                  cancelled ? "aborted" : (e == ESP_OK ? "complete" : "failed"),
                  n, esp_err_to_name(restore));
}
static void diagnose(unsigned ch, unsigned id, unsigned group, unsigned power) {
    if (power < 3 || power > 7) { result(ESP_ERR_INVALID_ARG); return; }
    esp_err_t e = godox_tx_configure(ch, id, group, power);
    if (e != ESP_OK) { result(e); return; }
    const int corrections[] = {-77, 0, -50, 50, -100, 100, -150, 150, -200, 200, -250, 250};
    const unsigned modes[] = {0, 1, 2, 2, 2};
    const unsigned gaps[] = {20, 0, 20, 80, 200};
    unsigned n = 0;
    bool cancelled = false;
    Serial.printf("DIAG CH%02u ID%02u G%u: 60 cases; power cycle 1/128..1/8; BOOT=stop\n",
                  ch, id, group);
    for (int corr : corrections) {
        for (unsigned k = 0; k < 5 && !cancelled && e == ESP_OK; k++) {
            const unsigned p = diagnostic_power(power, n, n / 5);
            if (abort_probe()) { cancelled = true; break; }
            ++n;
            e = diagnostic_case(ch, id, group, p, corr, modes[k], gaps[k], n, 60, cancelled);
        }
        if (cancelled || e != ESP_OK) break;
    }
    finish_diagnostic(ch, id, group, power, e, cancelled, n);
}
static void fine(unsigned mode, unsigned gap, unsigned passes) {
    if (mode > 2 || gap > 1000 || passes < 1 || passes > 2) {
        result(ESP_ERR_INVALID_ARG); return;
    }
    const unsigned ch = 1, id = 0, group = 1, power = 7, total = passes * 21;
    unsigned n = 0;
    bool cancelled = false;
    esp_err_t e = ESP_OK;
    Serial.printf("FINE CH01 ID OFF A: %u cases, -100..+100 kHz by 10 kHz; BOOT=stop\n", total);
    for (unsigned pass = 0; pass < passes && !cancelled && e == ESP_OK; pass++) {
        for (int step = 0; step < 21 && !cancelled && e == ESP_OK; step++) {
            if (abort_probe()) { cancelled = true; break; }
            const int corr = pass == 0 ? -100 + 10 * step : 100 - 10 * step;
            const unsigned p = diagnostic_power(power, n);
            ++n;
            e = diagnostic_case(ch, id, group, p, corr, mode, gap, n, total, cancelled);
        }
    }
    finish_diagnostic(ch, id, group, power, e, cancelled, n);
}
/* Count short BOOT presses only in the observation window. A held press
 * aborts, and an interrupted shot is not scored as a miss. */
static bool collect_feedback(unsigned ms, unsigned &clicks, bool show_clicks) {
    const uint32_t start = millis();
    BenchFeedback feedback(start);
    while (true) {
        const uint32_t now = millis();
        // Do not admit a new click after the deadline. Allow an existing
        // press to finish (or abort) so a click cannot leak into the next shot.
        if (now - start >= ms && !feedback.pending()) break;
        const unsigned before = feedback.clicks;
        feedback.update(digitalRead(TRIGGER_BUTTON_PIN) == LOW, now);
        if (feedback.cancelled) {
            // Consume the press; loop() must not send a TEST on return.
            stable = previous = false;
            changed = millis();
            Serial.println("BENCH aborted (long BOOT press)");
            return false;
        }
        if (show_clicks && feedback.clicks != before)
            Serial.printf("  BOOT count=%u\n", feedback.clicks);
        delay(5);
    }
    stable = previous = true;
    changed = millis();
    clicks = feedback.clicks;
    return true;
}
static void benchmark_summary(const BenchStats *stats, unsigned count,
                              const int *corrections, bool single, int correction,
                              unsigned shots) {
    Serial.println("BENCH_SUMMARY_BEGIN");
    Serial.println("case,correction_khz,test_copies,prepare,planned,attempted,scored,missed,single,multiple,tx_error,unscored,success_pct");
    for (unsigned i = 0; i < count; ++i) {
        const BenchStats &s = stats[i];
        const int corr = single ? correction : corrections[i / 6];
        const unsigned scored = s.scored();
        Serial.printf("%u,%d,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,",
                      i+1, corr, (i%6)/2+1, i%2, shots,
                      unsigned(s.attempted), scored, unsigned(s.missed),
                      unsigned(s.single), unsigned(s.multiple),
                      unsigned(s.tx_error), s.unscored());
        if (scored) Serial.printf("%.1f\n", 100.0 * s.single / scored);
        else Serial.println("NA");
    }
    Serial.println("BENCH_SUMMARY_END");
}
/* The receiver is manually set to 1/128. No SYNC in this benchmark:
 * separate TEST reception from property reception and flash recycle effects. */
static void benchmark(bool single, int correction, unsigned shots) {
    if (correction < -250 || correction > 250 || shots < 1 || shots > 10) {
        result(ESP_ERR_INVALID_ARG); return;
    }
    const int corrections[] = {-200,-175,-150,-125,-100,-77,-75,-50,-25,0,25,50,75,100,125,150,175,200};
    const unsigned count = single ? 1 : sizeof(corrections)/sizeof(corrections[0]);
    const unsigned total = count * 6;
    BenchStats stats[sizeof(corrections)/sizeof(corrections[0]) * 6] = {};
    unsigned n = 0, ignored = 0;
    bool cancelled = false;
    esp_err_t e = godox_tx_configure(1, 0, 1, 7);
    if (e != ESP_OK) { result(e); return; }
    Serial.printf("BENCH CH01 ID OFF group A: %u cases x %u shots; DSP=%c scale=%u; MF12 1/128; no SYNC\n",
                  total, shots, char('A' + dsp_profile), dsp_scale);
    Serial.println("After each shot: BOOT once per observed flash, 2 s to answer; hold >=700 ms to stop.");
    // Ignore clicks before the first shot, but allow cancellation.
    if (!collect_feedback(800, ignored, false)) cancelled = true;
    for (unsigned i = 0; i < count && !cancelled && e == ESP_OK; ++i) {
        int corr = single ? correction : corrections[i];
        for (unsigned rep = 1; rep <= 3 && !cancelled && e == ESP_OK; ++rep) {
            for (unsigned mode = 1; mode <= 2 && !cancelled && e == ESP_OK; ++mode) {
                ++n;
                BenchStats &s = stats[n-1];
                e = godox_tx_set_diagnostics(corr * 1000, mode, 20);
                if (e == ESP_OK) e = godox_tx_set_test_repeats(rep, 900);
                if (e != ESP_OK) break;
                Serial.printf("\nCASE %03u/%u corr=%+d kHz TEST copies=%u PREPARE=%s\n",
                              n, total, corr, rep, mode == 2 ? "yes" : "no");
                for (unsigned j = 1; j <= shots && !cancelled && e == ESP_OK; ++j) {
                    Serial.printf("CASE %03u SHOT %u/%u : ", n, j, shots);
                    ++s.attempted;
                    uint32_t t = micros();
                    e = godox_tx_fire();
                    uint32_t elapsed = micros() - t;
                    Serial.printf("%s TX_us=%lu\n", esp_err_to_name(e), (unsigned long)elapsed);
                    if (e != ESP_OK) { ++s.tx_error; break; }
                    Serial.println("  OBSERVE: BOOT once per flash (2 s)");
                    unsigned clicks = 0;
                    if (!collect_feedback(2000, clicks, true)) { cancelled = true; break; }
                    s.record(clicks);
                    Serial.printf("  OBSERVED=%u (%s)\n", clicks,
                                  clicks == 0 ? "MISS" : (clicks == 1 ? "SINGLE" : "MULTIPLE"));
                }
                if (!cancelled && e == ESP_OK && !collect_feedback(800, ignored, false)) cancelled = true;
            }
        }
    }
    esp_err_t restore = godox_tx_set_test_repeats(GODOX_TX_DEFAULT_TEST_REPEATS, GODOX_TX_DEFAULT_TEST_GAP_US);
    if (restore == ESP_OK) restore = godox_tx_set_diagnostics(GODOX_TX_DEFAULT_CORRECTION_HZ, GODOX_TX_DEFAULT_FIRE_MODE, GODOX_TX_DEFAULT_PREPARE_GAP_MS);
    Serial.printf("BENCH %s after %u cases; default RF settings restored: %s\n",
                  cancelled ? "aborted" : (e == ESP_OK ? "complete" : "failed"),
                  n, esp_err_to_name(restore));
    benchmark_summary(stats, n, corrections, single, correction, shots);
}
/* RF lab runs one frame per loop; normal commands and BOOT fire are
 * inhibited while it runs. Stop is processed between bounded RF calls. */
static bool rf_running, rf_prepare;
static unsigned rf_count, rf_sent, rf_period;
static uint32_t rf_due, rf_started;
static int32_t rf_correction; // independent of normal TX calibration
/* Independent nonblocking sequences. No modification of saved RF/DSP settings. */
static unsigned sweep_kind, sweep_step, sweep_cycles, sweep_cycle, sweep_dwell;
static unsigned sweep_probe, sweep_scale;
static uint32_t sweep_due, sweep_start;
static bool sweep_gap, reference_started, reference_fault;
static const int32_t sweep_offsets[] = {-250000, -125000, 0, 125000, 250000, 125000, 0, -125000};
static unsigned phy_channel() { return 1 + 2 * (sweep_step / 3); }
static unsigned phy_mode() {
    const unsigned modes[] = {0, 1, 3};
    return modes[sweep_step % 3];
}
static const uint32_t long_windows[] = {380, 1000, 5000, 20000};
static const unsigned long_modes[] = {1, 5, 3, 4}; // zero, -1, +1, +2 MHz
static unsigned long_mode() {
    return sweep_step == 0 ? 0 : long_modes[(sweep_step-1)%4];
}
static uint32_t long_window() {
    return sweep_step == 0 ? 380 : long_windows[(sweep_step-1)/4];
}
static const char *const probe_labels[] = {
    "PHY no PLAY", "zero IQ", "DC 2412 MHz", "+1 MHz 2413", "+2 MHz 2414", "-1 MHz 2411"
};
static void reference_cleanup() {
    if (!reference_started) return;
    esp_err_t e = rf_reference_stop();
    if (e != ESP_OK) {
        Serial.printf("REFERENCE cleanup error %s; reset board\n", esp_err_to_name(e));
        reference_fault = true;
    } else reference_started = false;
}
static void sweep_finish(const char *why) {
    reference_cleanup();
    sweep_kind = 0;
    Serial.printf("SWEEP %s\n", why);
}
static void sweep_label() {
    if (sweep_kind == 1)
        Serial.printf("W %u/%u step %u: %lld Hz DSP=%c scale=%u\n", sweep_cycle+1, sweep_cycles,
                      sweep_step+1, (long long)(2413000000LL+sweep_offsets[sweep_step]),
                      char('A'+dsp_profile), dsp_scale);
    else if (sweep_kind >= 6) {
        unsigned ch = 1 + 2*sweep_step, lo = 2412 + 5*(ch-1);
        Serial.printf("%s %u/%u step %u/6 CH%u expected=%u MHz\n",
                      sweep_kind == 6 ? "WIFI" : (sweep_kind == 7 ? "CW" : "IQ"),
                      sweep_cycle+1, sweep_cycles, sweep_step+1, ch, lo+(sweep_kind==8));
    }
    else if (sweep_kind == 5) {
        unsigned ch = phy_channel(), lo = 2412 + 5*(ch-1), mode = phy_mode();
        Serial.printf("H %u/%u step %u/18 CH%u LO=%u MHz r%u %s expected=%u MHz scale=%u\n",
                      sweep_cycle+1, sweep_cycles, sweep_step+1, ch, lo, mode,
                      mode == 0 ? "no PLAY" : (mode == 1 ? "zero IQ" : "tone +1 MHz"),
                      mode == 3 ? lo+1 : 0, sweep_scale);
    }
    else if (sweep_kind == 4) {
        Serial.printf("V %u/%u step %u/17 r%u %s PLAY=%lu us scale=%u\n",
                      sweep_cycle+1, sweep_cycles, sweep_step+1, long_mode(),
                      probe_labels[long_mode()],
                      (unsigned long)(long_mode() ? long_window() : 0), sweep_scale);
    } else {
        unsigned mode = sweep_kind == 2 ? sweep_step : sweep_probe;
        Serial.printf("R %u/%u r%u %s scale=%u\n", sweep_cycle+1, sweep_cycles,
                      mode, probe_labels[mode], sweep_scale);
    }
}
static void sweep_begin(unsigned kind, unsigned dwell, unsigned cycles, unsigned probe = 0) {
    if (dwell < 250 || dwell > 5000 || cycles < 1 || cycles > 10 || probe > 5) {
        Serial.println("SWEEP invalid: dwell 250..5000 ms, cycles 1..10"); return;
    }
    sweep_kind = kind; sweep_dwell = dwell; sweep_cycles = cycles;
    sweep_step = sweep_cycle = 0; sweep_probe = probe; sweep_scale = dsp_scale;
    sweep_gap = false; sweep_start = sweep_due = millis();
    Serial.printf("SWEEP start: %u ms burst interval, s or BOOT to stop\n", kind >= 4 ? 150u : 50u);
    sweep_label();
}
static void sweep_tick() {
    if (!sweep_kind) return;
    if (digitalRead(TRIGGER_BUTTON_PIN) == LOW) {
        stable = previous = false; changed = millis();
        sweep_finish("aborted (BOOT)"); return;
    }
    uint32_t now = millis();
    if (sweep_gap) {
        if (now - sweep_start < 250) return;
        sweep_gap = false; sweep_start = sweep_due = now; sweep_label();
    } else if (now - sweep_start >= sweep_dwell) {
        reference_cleanup();
        if (reference_fault) { sweep_finish("failed; reset board"); return; }
        unsigned steps = sweep_kind == 1 ? 8 : (sweep_kind == 2 ? 6 : (sweep_kind == 4 ? 17 : (sweep_kind == 5 ? 18 : (sweep_kind >= 6 ? 6 : 1))));
        if (++sweep_step == steps) {
            sweep_step = 0;
            if (++sweep_cycle == sweep_cycles) { sweep_finish("complete"); return; }
        }
        sweep_gap = true; sweep_start = now;
        return;
    }
    if (static_cast<int32_t>(now - sweep_due) < 0) return;
    sweep_due = now + (sweep_kind >= 4 ? 150 : 50);
    esp_err_t e = ESP_OK;
    if (sweep_kind == 6 || sweep_kind == 7) {
        if (!reference_started) {
            e = rf_reference_start(sweep_kind == 7, 1+2*sweep_step);
            if (e == ESP_OK) {
                reference_started = true;
                sweep_start = millis(); // full dwell after driver startup
            } else {
                reference_fault = true; // require reset after failed init
            }
        }
        if (e == ESP_OK) e = rf_reference_pulse();
    } else e = sweep_kind == 1
        ? godox_tx_rf_frame(false, sweep_offsets[sweep_step])
        : sweep_kind == 8
            ? godox_tx_rf_probe_channel(1+2*sweep_step, 3, sweep_scale, 20000, false)
        : sweep_kind == 5
            ? godox_tx_rf_probe_channel(phy_channel(), phy_mode(), sweep_scale, 20000, false)
        : sweep_kind == 4
            ? godox_tx_rf_probe_long(long_mode(), sweep_scale, long_window())
            : godox_tx_rf_probe(sweep_kind == 2 ? sweep_step : sweep_probe, sweep_scale);
    if (e != ESP_OK) {
        Serial.println(esp_err_to_name(e));
        sweep_finish("failed");
    }
}
static void rf_finish(const char *reason) {
    rf_running = false;
    Serial.printf("RF %s: %u/%u frames, elapsed=%lu ms\n",
                  reason, rf_sent, rf_count, (unsigned long)(millis() - rf_started));
}
static void rf_start(bool prepare, unsigned count, unsigned period) {
    if (count < 1 || count > 1000 || period < 20 || period > 10000) {
        result(ESP_ERR_INVALID_ARG); return;
    }
    rf_prepare = prepare; rf_count = count; rf_sent = 0; rf_period = period;
    rf_started = rf_due = millis(); rf_running = true;
    Serial.printf("RF %s CH01 ID OFF freq=%lld Hz DSP=%c scale=%u copies=1 count=%u period=%u ms; s or BOOT to stop\n",
                  prepare ? "PREPARE" : "TEST", (long long)(2413000000LL + rf_correction), char('A' + dsp_profile), dsp_scale, count, period);
}
static void rf_tick() {
    if (!rf_running) return;
    if (digitalRead(TRIGGER_BUTTON_PIN) == LOW) {
        stable = previous = false; changed = millis();
        rf_finish("aborted (BOOT)"); return;
    }
    const uint32_t now = millis();
    if (static_cast<int32_t>(now - rf_due) < 0) return;
    // Start-to-start spacing, no catch-up burst if the RF call overruns.
    rf_due = now + rf_period;
    esp_err_t e = godox_tx_rf_frame(rf_prepare, rf_correction);
    if (e != ESP_OK) { result(e); rf_finish("failed"); return; }
    if (++rf_sent == rf_count) rf_finish("complete");
}
/* Fixed-condition benchmark: one TEST per trial, no PREPARE or SYNC.
 * Same nominal frequency as the RF lab; manually set MF12 to 1/128. */
static void dsp_bench(unsigned shots) {
    if (shots < 1 || shots > 100) { result(ESP_ERR_INVALID_ARG); return; }
    BenchStats stats = {};
    unsigned ignored = 0;
    bool ok = collect_feedback(800, ignored, false);
    Serial.printf("DSP BENCH %c scale=%u corr_hz=%ld CH01 ID OFF TEST x1; MF12 1/128; BOOT clicks; hold to abort\n",
                  char('A' + dsp_profile), dsp_scale, (long)rf_correction);
    for (unsigned i = 0; i < shots && ok; ++i) {
        ++stats.attempted;
        esp_err_t e = godox_tx_rf_frame(false, rf_correction);
        Serial.printf("SHOT %u/%u: %s\n", i+1, shots, esp_err_to_name(e));
        if (e != ESP_OK) { ++stats.tx_error; break; }
        unsigned clicks = 0;
        Serial.println("OBSERVE: BOOT once per flash (2 s)");
        ok = collect_feedback(2000, clicks, true);
        if (ok) stats.record(clicks);
    }
    Serial.println("DSP_BENCH_BEGIN");
    Serial.println("profile,scale,correction_hz,planned,attempted,scored,missed,single,multiple,tx_error,unscored");
    Serial.printf("%c,%u,%ld,%u,%u,%u,%u,%u,%u,%u,%u\n",
                  char('A' + dsp_profile), dsp_scale, (long)rf_correction, shots,
                  unsigned(stats.attempted), stats.scored(), unsigned(stats.missed),
                  unsigned(stats.single), unsigned(stats.multiple), unsigned(stats.tx_error), stats.unscored());
    Serial.println("DSP_BENCH_END");
}
static void command(const char *s) {
    unsigned ch, id, group, power, count, mode, gap, passes, reps, shots;
    int correction;
    char tail;
    if (!strcmp(s, "rf_stop") || !strcmp(s, "s")) {
        if (sweep_kind) sweep_finish("stopped");
        else if (rf_running) rf_finish("stopped");
        else Serial.println("RF idle");
        return;
    }
    if (rf_running || sweep_kind) { Serial.println("RF busy; use s"); return; }
    if (reference_fault) { Serial.println("REFERENCE fault; reset board"); return; }
    if (strlen(s) == 1 && s[0] >= 'a' && s[0] <= 'd') dsp_select(unsigned(s[0] - 'a'), dsp_scale);
    else if (!strcmp(s, "l")) dsp_status();
    else if (sscanf(s, "l %u %c", &count, &tail) == 1) dsp_select(dsp_profile, count);
    else if (!strcmp(s, "wifi")) sweep_begin(6, 3000, 1);
    else if (sscanf(s, "wifi %u %u %c", &count, &gap, &tail) == 2) sweep_begin(6, count, gap);
    else if (!strcmp(s, "cw")) sweep_begin(7, 3000, 1);
    else if (sscanf(s, "cw %u %u %c", &count, &gap, &tail) == 2) sweep_begin(7, count, gap);
    else if (!strcmp(s, "iq")) sweep_begin(8, 3000, 1);
    else if (sscanf(s, "iq %u %u %c", &count, &gap, &tail) == 2) sweep_begin(8, count, gap);
    else if (!strcmp(s, "h")) sweep_begin(5, 1500, 1);
    else if (sscanf(s, "h %u %u %c", &count, &gap, &tail) == 2) sweep_begin(5, count, gap);
    else if (!strcmp(s, "reg")) result(godox_tx_rf_probe_channel(1, 3, dsp_scale, 20000, true));
    else if (sscanf(s, "reg %u %u %c", &ch, &mode, &tail) == 2)
        result(godox_tx_rf_probe_channel(ch, mode, dsp_scale, 20000, true));
    else if (!strcmp(s, "v")) sweep_begin(4, 1500, 1);
    else if (sscanf(s, "v %u %u %c", &count, &gap, &tail) == 2) sweep_begin(4, count, gap);
    else if (!strcmp(s, "w")) sweep_begin(1, 1000, 2);
    else if (sscanf(s, "w %u %u %c", &count, &gap, &tail) == 2) sweep_begin(1, count, gap);
    else if (!strcmp(s, "r")) sweep_begin(2, 1000, 2);
    else if (sscanf(s, "r %u %u %c", &count, &gap, &tail) == 2) sweep_begin(2, count, gap);
    else if (strlen(s) == 2 && s[0] == 'r' && s[1] >= '0' && s[1] <= '5')
        sweep_begin(3, 1000, 1, unsigned(s[1]-'0'));
    else if (!strcmp(s, "t")) rf_start(false, 50, 100);
    else if (!strcmp(s, "p")) rf_start(true, 50, 100);
    else if (sscanf(s, "t %u %u %c", &count, &gap, &tail) == 2) rf_start(false, count, gap);
    else if (sscanf(s, "p %u %u %c", &count, &gap, &tail) == 2) rf_start(true, count, gap);
    else if (!strcmp(s, "n")) dsp_bench(100);
    else if (sscanf(s, "n %u %c", &count, &tail) == 1) dsp_bench(count);
    else if (!strcmp(s, "f")) Serial.printf("RF freq=%lld Hz\n", (long long)(2413000000LL + rf_correction));
    else if (sscanf(s, "rf_test %u %u %c", &count, &gap, &tail) == 2)
        rf_start(false, count, gap);
    else if (sscanf(s, "rf_prepare %u %u %c", &count, &gap, &tail) == 2)
        rf_start(true, count, gap);
    else if (!strncmp(s, "rf_freq ", 8) || !strncmp(s, "f ", 2)) {
        char *end;
        const char *arg = s + (s[0] == 'f' ? 2 : 8);
        double mhz = strtod(arg, &end);
        if (end == arg || *end || !(mhz >= 2412.75 && mhz <= 2413.25)) {
            result(ESP_ERR_INVALID_ARG); return;
        }
        double hz = (mhz - 2413.0) * 1000000.0;
        rf_correction = static_cast<int32_t>(hz + (hz >= 0 ? 0.5 : -0.5));
        Serial.printf("RF frequency=%lld Hz correction=%ld Hz\n",
                      (long long)(2413000000LL + rf_correction), (long)rf_correction);
    }
    else if (!strcmp(s, "fire")) result(godox_tx_fire());
    else if (!strcmp(s, "sync")) result(godox_tx_sync_power());
    else if (!strcmp(s, "diag")) diagnose(1, 0, 1, 7);
    else if (!strcmp(s, "bench")) benchmark(false, 0, 3);
    else if (sscanf(s, "bench %d %u %c", &correction, &shots, &tail) == 2)
        benchmark(true, correction, shots);
    else if (sscanf(s, "bench %d %c", &correction, &tail) == 1)
        benchmark(true, correction, 3);
    else if (sscanf(s, "reps %u %u %c", &reps, &gap, &tail) == 2)
        result(godox_tx_set_test_repeats(reps, gap));
    else if (sscanf(s, "reps %u %c", &reps, &tail) == 1)
        result(godox_tx_set_test_repeats(reps, 900));
    else if (!strcmp(s, "fine")) fine(0, 20, 2);
    else if (sscanf(s, "fine %u %u %u %c", &mode, &gap, &passes, &tail) == 3)
        fine(mode, gap, passes);
    else if (sscanf(s, "diag %u %u %u %u %c", &ch, &id, &group, &power, &tail) == 4)
        diagnose(ch, id, group, power);
    else if (sscanf(s, "probe %d %u %u %c", &correction, &mode, &gap, &tail) == 3) {
        if (correction < -250 || correction > 250) { result(ESP_ERR_INVALID_ARG); return; }
        esp_err_t e = godox_tx_set_diagnostics(correction * 1000, mode, gap);
        if (e == ESP_OK) e = godox_tx_fire();
        result(e);
    }
    else if (sscanf(s, "rapid %u %c", &count, &tail) == 1) rapid(count);
    else if (sscanf(s, "scan %u %u %c", &id, &power, &tail) == 2) scan(id, power);
    else if (sscanf(s, "config %u %u %u %u %c", &ch, &id, &group, &power, &tail) == 4)
        result(godox_tx_configure(ch, id, group, power));
    else {
        Serial.println("wifi/cw/iq [DWELL_MS CYCLES] = six-channel reference sweeps; reboot between tests");
        Serial.println("h [DWELL_MS CYCLES] = PHY channel sweep | reg [WIFI_CH MODE] = one register/SRAM trace");
        Serial.println("v [DWELL_MS CYCLES] = 17-stage long IQ diagnostic (380/1000/5000/20000 us)");
        Serial.println("w [DWELL_MS CYCLES] = frequency sweep | r [DWELL_MS CYCLES] = PHY/IQ sequence | r0..r5 = individual probe");
        Serial.println("a/b/c/d = DSP profiles | l [1..384] = scale/status | t/p [COUNT PERIOD_MS] | s = stop | f [MHz] | n [SHOTS] = fixed bench");
        Serial.println("fire | sync | rapid COUNT | scan ID STOP | config CH ID GROUP STOP | diag [CH ID GROUP STOP] | fine [MODE GAP_MS PASSES] | probe CORR_KHZ MODE GAP_MS | bench [CORR_KHZ [SHOTS]] | reps N [GAP_US] | rf_test COUNT PERIOD_MS | rf_prepare COUNT PERIOD_MS | rf_freq MHZ | rf_stop");
    }
}
void setup() {
    Serial.begin(115200);
    pinMode(TRIGGER_BUTTON_PIN, INPUT_PULLUP);
    delay(300);
    dsp_select(GODOX_TX_DEFAULT_PROFILE, GODOX_TX_DEFAULT_SCALE);
    Serial.println("Godox C3 TX Arduino : CH01 ID OFF A 1/128. 0 Hz correction; TEST x1; no PREPARE.");
    Serial.println("BOOT/fire = TEST; sync = puissance.");
    command("help");
}
void loop() {
    // Bound console work so an incoming stream cannot starve BOOT polling.
    for (unsigned n = 0; n < 64 && Serial.available(); n++) {
        char c = static_cast<char>(Serial.read());
        if (c == '\r' || c == '\n') {
            if (overflow) Serial.println("Commande trop longue");
            else if (used > 0) {
                line[used] = '\0';
                Serial.print(">"); Serial.println(line);
                command(line);
            }
            used = 0; overflow = false;
        } else if (used + 1 < sizeof(line) && !overflow) line[used++] = c;
        else overflow = true;
    }
    if (reference_fault) { delay(1); return; }
    if (sweep_kind) { sweep_tick(); delay(1); return; }
    if (rf_running) { rf_tick(); delay(1); return; }
    bool now = digitalRead(TRIGGER_BUTTON_PIN);
    if (now != previous) { previous = now; changed = millis(); }
    if (now != stable && static_cast<uint32_t>(millis() - changed) >= 30) {
        stable = now;
        if (!stable) result(godox_tx_fire());
    }
    delay(1);
}
