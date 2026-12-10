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
static void command(const char *s) {
    unsigned ch, id, group, power;
    char tail;
    if (!strcmp(s, "fire")) result(godox_tx_fire());
    else if (!strcmp(s, "sync")) result(godox_tx_sync_power());
    else if (sscanf(s, "config %u %u %u %u %c", &ch, &id, &group, &power, &tail) == 4)
        result(godox_tx_configure(ch, id, group, power));
    else Serial.println("fire | sync | config CH ID GROUP STOP : CH=1..32 ID=0..99 GROUP=0..5 STOP=0..7");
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
        if (c == '\r') continue;
        if (c == '\n') {
            if (overflow) Serial.println("Commande trop longue");
            else { line[used] = '\0'; command(line); }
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
