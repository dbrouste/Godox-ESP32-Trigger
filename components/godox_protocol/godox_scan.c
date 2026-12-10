/* SPDX-License-Identifier: GPL-3.0-or-later
 * Local FFT detector and band planner. Candidate-first architecture and the
 * second frequency table follow Ran-ying/esp32-godox-flash c05b3a9,
 * main/detect_w32.c and main/dsp/channels.inc (GPL-3.0-or-later).
 */
#include "godox_scan.h"
#include "godox_protocol.h"
#ifdef ESP_PLATFORM
#include "sdkconfig.h"
#endif
#include <math.h>
#include <string.h>
#ifdef __TINYC__
#define cosf(x) ((float)cos(x))
#define sinf(x) ((float)sin(x))
#endif
enum { N = 256 };
static int16_t twiddle[N / 2][2], window[N];
static const unsigned wifi_bands[6] = {2, 4, 6, 8, 10, 11};
unsigned godox_scan_wifi(unsigned band) { return band < 6 ? wifi_bands[band] : 0; }
unsigned godox_scan_band(unsigned ch) { return ch >= 1 && ch <= 32 ? (ch - 1) / 6 : 6; }
int32_t godox_scan_offset(unsigned ch, unsigned variant, unsigned wifi) {
    uint32_t hz;
    unsigned unused;
    int32_t offset;
    if (variant > 1 || wifi < 1 || wifi > 13 || !godox_channel_plan(ch, &hz, &unused, &offset))
        return INT32_MAX;
    static const int16_t delta_khz[32] = {0,   0,   0, 0,   0,   0, 0,   0,   750, 0,   0,
                                          750, 0,   0, 250, 0,   0, 750, 0,   0,   750, 0,
                                          0,   750, 0, 0,   750, 0, 0,   750, 0,   0};
    return (int32_t)((int64_t)hz - (2412000000LL + (wifi - 1) * 5000000LL)) +
           (variant ? delta_khz[ch - 1] * 1000 : 0);
}
static int16_t round_i16(float x) { return (int16_t)(x >= 0.0f ? x + 0.5f : x - 0.5f); }
void godox_scan_init(void) {
    for (unsigned k = 0; k < N / 2; k++) {
        twiddle[k][0] = round_i16(cosf(-6.28318530718f * k / N) * 32767.0f);
        twiddle[k][1] = round_i16(sinf(-6.28318530718f * k / N) * 32767.0f);
    }
    for (unsigned k = 0; k < N; k++)
        window[k] = round_i16((.5f - .5f * cosf(6.28318530718f * k / (N - 1))) * 16384.0f);
}
static void fft(int32_t re[N], int32_t im[N]) {
    for (unsigned i = 1, j = 0; i < N; i++) {
        unsigned bit = N / 2;
        for (; j & bit; bit >>= 1)
            j ^= bit;
        j ^= bit;
        if (i < j) {
            int32_t v = re[i];
            re[i] = re[j];
            re[j] = v;
            v = im[i];
            im[i] = im[j];
            im[j] = v;
        }
    }
    for (unsigned length = 2; length <= N; length *= 2) {
        unsigned half = length / 2, step = N / length;
        for (unsigned base = 0; base < N; base += length)
            for (unsigned j = 0; j < half; j++) {
                int32_t c = twiddle[j * step][0], s = twiddle[j * step][1];
                unsigned a = base + j, b = a + half;
                int32_t r = (int32_t)(((int64_t)re[b] * c - (int64_t)im[b] * s) >> 15);
                int32_t i = (int32_t)(((int64_t)re[b] * s + (int64_t)im[b] * c) >> 15);
                re[b] = re[a] - r;
                im[b] = im[a] - i;
                re[a] += r;
                im[a] += i;
            }
    }
}
unsigned godox_scan_detect_wifi(const int8_t *iq, size_t count, unsigned wifi,
                                godox_scan_candidate_t out[GODOX_SCAN_CANDIDATES]) {
    if (!iq || !out || count < 5184 || count > 16380 || wifi < 1 || wifi > 13)
        return 0;
    int32_t re[N], im[N];
    uint64_t power[N] = {0};
    for (unsigned w = 0; w < 9; w++) {
        unsigned at = (unsigned)((count - N) * w / 8);
        int32_t sum_i = 0, sum_q = 0;
        const int8_t *src = iq + 2 * at;
        for (unsigned k = 0; k < N; k++) {
            sum_i += src[2 * k];
            sum_q += src[2 * k + 1];
        }
        for (unsigned k = 0; k < N; k++) {
            int32_t di = (int32_t)src[2 * k] * (int32_t)N - sum_i;
            int32_t dq = (int32_t)src[2 * k + 1] * (int32_t)N - sum_q;
            re[k] = (int32_t)(((int64_t)di * window[k]) >> 9);
            im[k] = (int32_t)(((int64_t)dq * window[k]) >> 9);
        }
        fft(re, im);
        for (unsigned k = 0; k < N; k++) {
            uint64_t p = (uint64_t)((int64_t)re[k] * re[k] + (int64_t)im[k] * im[k]);
            if (p > power[k])
                power[k] = p;
        }
    }
    unsigned n = 0;
    for (unsigned ch = 1; ch <= 32; ch++) {

        int32_t previous = INT32_MAX;
        for (unsigned v = 0; v < 2; v++) {
            int32_t offset = godox_scan_offset(ch, v, wifi);
            if (offset > 5000000 || offset < -5000000 || offset == previous)
                continue;
            previous = offset;
            int32_t num = -(offset / 1000) * (int32_t)N;
            int bin = (int)((num + (num >= 0 ? 8000 : -8000)) / 16000);
            uint64_t peak = 0, noise = 1ULL << 26; /* 8192^2 == 1.0 LSB^2 in Q13 */
            for (int d = -4; d <= 4; d++) {
                uint64_t p = power[(bin + d) & (N - 1)];
                if (p > peak)
                    peak = p;
            }
            for (int d = 8; d <= 12; d++)
                noise += power[(bin + d) & (N - 1)] + power[(bin - d) & (N - 1)];
            uint64_t pk = peak >> 12, ns = noise >> 12;
            float score = peak ? (float)((pk * 1280ULL) / ns) * (1.0f / 128.0f) : 0.0f;
            godox_scan_candidate_t c = {ch, offset, score};
            if (n == GODOX_SCAN_CANDIDATES)
                continue;
            unsigned pos = n++;
            while (pos && out[pos - 1].score < c.score) {
                out[pos] = out[pos - 1];
                pos--;
            }
            out[pos] = c;
        }
    }
    return n;
}

unsigned godox_scan_detect(const int8_t *iq, size_t count, unsigned band,
                           godox_scan_candidate_t out[GODOX_SCAN_CANDIDATES]) {
    return godox_scan_detect_wifi(iq, count, godox_scan_wifi(band), out);
}
unsigned godox_scan_locate(unsigned wifi, int32_t native_hz) {
    if (wifi < 1 || wifi > 13 || native_hz < -20000000 || native_hz > 20000000)
        return 0;
#if defined(ESP_PLATFORM) && CONFIG_IDF_TARGET_ESP32C3
    /* Accommodate C3 crystal tolerance (+77 kHz on SuperMini) while staying 8x inside 1.25 MHz CH spacing. */
    const int32_t eval_hz = native_hz - 40000;
    const int max_err = 160000;
#else
    const int32_t eval_hz = native_hz;
    const int max_err = 100000;
#endif
    int best = 16000000, second = 16000000;
    unsigned found = 0;
    for (unsigned ch = 1; ch <= 32; ch++) {
        int distance = 16000000;
        for (unsigned v = 0; v < 2; v++) {
            int d = godox_scan_offset(ch, v, wifi) + eval_hz;
            if (d < 0)
                d = -d;
            if (d < distance)
                distance = d;
        }
        if (distance < best) {
            second = best;
            best = distance;
            found = ch;
        } else if (distance < second)
            second = distance;
    }
    return best < max_err && second - best >= 50000 ? found : 0;
}
int godox_scan_confirm(godox_scan_confirmation_t *s, unsigned ch, unsigned id, unsigned rate,
                       uint32_t ms) {
    if (!s || ch < 1 || ch > 32 || id > 99 || (rate != 16000000 && rate != 40000000))
        return 0;
    unsigned mask = rate == 16000000 ? 1 : 2;
    unsigned oldest = 0;
    uint32_t age = 0;
    for (unsigned k = 0; k < 32; k++) {
        godox_scan_vote_t *v = &s->votes[k];
        if (v->ch == ch && v->id == id && (uint32_t)(ms - v->last_ms) < 30000) {
            v->last_ms = ms;
            v->rate_mask |= mask;
            if (v->rate_mask & (v->rate_mask - 1))
                return 1;
            return 0;
        }
        if (!v->ch && age != UINT32_MAX) {
            oldest = k;
            age = UINT32_MAX;
        } else if (age != UINT32_MAX && (uint32_t)(ms - v->last_ms) > age) {
            oldest = k;
            age = ms - v->last_ms;
        }
    }
    /* A40MS/s header cannot create evidence on its own. */
    if (rate != 16000000)
        return 0;
    s->votes[oldest] = (godox_scan_vote_t){ms, ms - 2000u, mask, ch, id};
    return -1;
}

unsigned godox_scan_pending(godox_scan_confirmation_t *s, uint32_t ms) {
    unsigned chosen = 32;
    uint32_t oldest = 0;
    for (unsigned k = 0; k < 32; k++) {
        godox_scan_vote_t *v = &s->votes[k];
        uint32_t waiting = ms - v->request_ms;
        if (v->ch && v->rate_mask == 1 && (uint32_t)(ms - v->last_ms) < 30000 && waiting >= 1500 &&
            (chosen == 32 || waiting > oldest)) {
            chosen = k;
            oldest = waiting;
        }
    }
    if (chosen == 32)
        return 0;
    s->votes[chosen].request_ms = ms;
    return s->votes[chosen].ch;
}
