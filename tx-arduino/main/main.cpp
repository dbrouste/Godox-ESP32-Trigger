/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <Arduino.h>
#include <stdio.h>
#include <string.h>
#include "godox_tx.h"

static constexpr unsigned TRIGGER_BUTTON_PIN = 9;
static char line[96];
static size_t used;
static bool overflow;
static bool stable = true, previous = true;
static uint32_t changed;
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
    esp_err_t restore = godox_tx_set_diagnostics(-77000, 0, 20);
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
/* The receiver is manually set to 1/128. No SYNC in this benchmark:
 * separate TEST reception from property reception and flash recycle effects. */
static void benchmark(bool single, int correction, unsigned shots) {
    if (correction < -250 || correction > 250 || shots < 1 || shots > 10) {
        result(ESP_ERR_INVALID_ARG); return;
    }
    const int corrections[] = {-200,-175,-150,-125,-100,-77,-75,-50,-25,0,25,50,75,100,125,150,175,200};
    const unsigned count = single ? 1 : sizeof(corrections)/sizeof(corrections[0]);
    const unsigned total = count * 6;
    unsigned n = 0;
    bool cancelled = false;
    esp_err_t e = godox_tx_configure(1, 0, 1, 7);
    if (e != ESP_OK) { result(e); return; }
    Serial.printf("BENCH CH01 ID OFF A: %u cases x %u shots; manually set MF12 1/128; no SYNC; BOOT=stop\n",
                  total, shots);
    for (unsigned i = 0; i < count && !cancelled && e == ESP_OK; ++i) {
        int corr = single ? correction : corrections[i];
        for (unsigned rep = 1; rep <= 3 && !cancelled && e == ESP_OK; ++rep) {
            for (unsigned mode = 1; mode <= 2 && !cancelled && e == ESP_OK; ++mode) {
                if (abort_probe()) { cancelled = true; break; }
                ++n;
                e = godox_tx_set_diagnostics(corr * 1000, mode, 20);
                if (e == ESP_OK) e = godox_tx_set_test_repeats(rep, 900);
                if (e != ESP_OK) break;
                Serial.printf("\nCASE %03u/%u corr=%+d kHz TEST copies=%u PREPARE=%s\n",
                              n, total, corr, rep, mode == 2 ? "yes" : "no");
                for (unsigned j = 1; j <= shots && !cancelled && e == ESP_OK; ++j) {
                    if (abort_probe()) { cancelled = true; break; }
                    Serial.printf("CASE %03u SHOT %u/%u : ", n, j, shots);
                    uint32_t t = micros();
                    e = godox_tx_fire();
                    uint32_t elapsed = micros() - t;
                    Serial.printf("%s TX_us=%lu\n", esp_err_to_name(e), (unsigned long)elapsed);
                    if (e == ESP_OK && !probe_pause(1200)) cancelled = true;
                }
                if (!cancelled && e == ESP_OK && !probe_pause(800)) cancelled = true;
            }
        }
    }
    esp_err_t restore = godox_tx_set_test_repeats(3, 900);
    if (restore == ESP_OK) restore = godox_tx_set_diagnostics(-77000, 0, 20);
    Serial.printf("BENCH %s after %u cases; default RF settings restored: %s\n",
                  cancelled ? "aborted" : (e == ESP_OK ? "complete" : "failed"),
                  n, esp_err_to_name(restore));
}
static void command(const char *s) {
    unsigned ch, id, group, power, count, mode, gap, passes, reps, shots;
    int correction;
    char tail;
    if (!strcmp(s, "fire")) result(godox_tx_fire());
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
    else Serial.println("fire | sync | rapid COUNT | scan ID STOP | config CH ID GROUP STOP | diag [CH ID GROUP STOP] | fine [MODE GAP_MS PASSES] | probe CORR_KHZ MODE GAP_MS | bench [CORR_KHZ [SHOTS]] | reps N [GAP_US]");
}
void setup() {
    Serial.begin(115200);
    pinMode(TRIGGER_BUTTON_PIN, INPUT_PULLUP);
    delay(300);
    Serial.println("Godox C3 TX Arduino : CH8 ID OFF A 1/128. BOOT/fire = TEST; sync = puissance.");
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
    bool now = digitalRead(TRIGGER_BUTTON_PIN);
    if (now != previous) { previous = now; changed = millis(); }
    if (now != stable && static_cast<uint32_t>(millis() - changed) >= 30) {
        stable = now;
        if (!stable) result(godox_tx_fire());
    }
    delay(1);
}
