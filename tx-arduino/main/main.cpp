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
static void diagnose(unsigned ch, unsigned id, unsigned group, unsigned power) {
    esp_err_t e = godox_tx_configure(ch, id, group, power);
    if (e != ESP_OK) { result(e); return; }
    const int corrections[] = {-77, 0, -50, 50, -100, 100, -150, 150, -200, 200, -250, 250};
    const unsigned modes[] = {0, 1, 2, 2, 2};
    const unsigned gaps[] = {20, 0, 20, 80, 200};
    unsigned n = 0;
    bool cancelled = false;
    Serial.printf("DIAG CH%02u ID%02u G%u 1/%u: 60 cases; BOOT=stop\n",
                  ch, id, group, 1u << power);
    for (int corr : corrections) {
        if (abort_probe()) { cancelled = true; break; }
        e = godox_tx_set_diagnostics(corr * 1000, 0, 20);
        if (e != ESP_OK) break;
        Serial.printf("SYNC corr=%+d kHz\n", corr);
        e = godox_tx_sync_power();
        result(e);
        if (e != ESP_OK) break;
        if (!probe_pause(400)) { cancelled = true; break; }
        for (unsigned k = 0; k < 5; k++) {
            if (abort_probe()) { cancelled = true; break; }
            Serial.printf("CASE %02u/60 corr=%+d kHz mode=%u gap=%u ms\n",
                          ++n, corr, modes[k], gaps[k]);
            e = godox_tx_set_diagnostics(corr * 1000, modes[k], gaps[k]);
            if (e == ESP_OK) e = godox_tx_fire();
            result(e);
            if (e != ESP_OK) break;
            if (!probe_pause(1200)) { cancelled = true; break; }
        }
        if (cancelled || e != ESP_OK) break;
    }
    esp_err_t restore = godox_tx_set_diagnostics(-77000, 0, 20);
    Serial.printf("DIAG %s after %u cases; defaults restored: %s\n",
                  cancelled ? "aborted" : (e == ESP_OK ? "complete" : "failed"),
                  n, esp_err_to_name(restore));
}
static void command(const char *s) {
    unsigned ch, id, group, power, count, mode, gap;
    int correction;
    char tail;
    if (!strcmp(s, "fire")) result(godox_tx_fire());
    else if (!strcmp(s, "sync")) result(godox_tx_sync_power());
    else if (!strcmp(s, "diag")) diagnose(1, 0, 1, 7);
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
    else Serial.println("fire | sync | rapid COUNT | scan ID STOP | config CH ID GROUP STOP | diag [CH ID GROUP STOP] | probe CORR_KHZ MODE GAP_MS");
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
