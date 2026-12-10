/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdint.h>

// Active-low GPIO is converted to pressed=true by the caller.
// A click is counted on debounced release, never on a long press.
class BenchFeedback {
public:
    static constexpr uint32_t debounce_ms = 30;
    static constexpr uint32_t long_press_ms = 700;
    unsigned clicks = 0;
    bool cancelled = false;

    explicit BenchFeedback(uint32_t now) : changed(now), down_since(now) {}

    void update(bool pressed, uint32_t now) {
        if (cancelled) return;
        if (pressed != raw) { raw = pressed; changed = now; }
        if (raw != down && now - changed >= debounce_ms) {
            down = raw;
            if (down) down_since = changed;
            else if (changed - down_since >= long_press_ms) cancelled = true;
            else ++clicks;
        }
        if (down && raw && now - down_since >= long_press_ms) cancelled = true;
    }
    // Finish a click already in progress when the observation window ends.
    bool pending() const { return raw || down; }
private:
    bool raw = false, down = false;
    uint32_t changed, down_since;
};

struct BenchStats {
    uint8_t attempted = 0, missed = 0, single = 0, multiple = 0, tx_error = 0;
    unsigned scored() const { return unsigned(missed) + single + multiple; }
    unsigned unscored() const { return attempted - scored() - tx_error; }
    void record(unsigned clicks) {
        if (clicks == 0) ++missed;
        else if (clicks == 1) ++single;
        else ++multiple;
    }
};
