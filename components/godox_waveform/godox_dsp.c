/* SPDX-License-Identifier: GPL-3.0-or-later
 * Mathematical implementation of the documented Godox FSK PHY.
 * Offline-generated interpolation kernel in dsp_tables.h; no vendor code.
 */
#include "godox_dsp.h"
#include "dsp_tables.h"
#ifdef ESP_PLATFORM
#include "sdkconfig.h"
#endif
#ifdef __wasm__
extern double cos(double), sin(double);
extern long lrint(double);
#else
#include <math.h>
#endif
#if defined(ESP_PLATFORM) && CONFIG_IDF_TARGET_ESP32C3
/* Compact scratch in 0x3fca0000..0x3fca25ff (<10 KiB), leaving 0x3fca2800..0x3fcaffff (54 KiB)
 * free to pre-stage the active 13,560 words of TEST waveform for ~25 ms zero-DSP SHOT! */
static int16_t *const fr_q15 = (int16_t *)0x3fca0000u; /* 800 int16 = 0x0640 */
static int16_t *const fi_q15 = (int16_t *)0x3fca0680u; /* 800 int16 = 0x0640 */
static int16_t *const sq_r   = (int16_t *)0x3fca1900u; /* 816 int16 = 0x0660 */
static int16_t *const sq_i   = (int16_t *)0x3fca1f60u; /* 816 int16 = 0x0660 */
/* Profiles: bit 0 = scale, bit 1 = Gaussian. Other targets retain A.
 * Single caller, same as DSP scratch. */
#ifndef GODOX_DSP_DEFAULT_PROFILE
#define GODOX_DSP_DEFAULT_PROFILE 0
#endif
static unsigned dsp_profile = GODOX_DSP_DEFAULT_PROFILE, dsp_scale = 48;
#if GODOX_DSP_FLASH_TABLES
#include "dsp_tables_q15.h"
#else
static int16_t sin_q15[1024];
static int16_t pulse_q15[17];
static int16_t fir_q15[15];
static int16_t sinc_q14[481];
static bool dsp_tables_ready;
#endif
#else
static float fr[792], fi[792], sr[806], si[806];
#endif
bool godox_dsp_set_profile(unsigned profile, unsigned scale) {
    if (profile > 3 || scale < 1 || scale > 384) return false;
#if defined(ESP_PLATFORM) && CONFIG_IDF_TARGET_ESP32C3
    dsp_profile = profile;
    dsp_scale = scale;
    return true;
#else
    return profile == 0;
#endif
}
static bool generate(const uint8_t *bits, size_t bit_count, int32_t offset_hz,
                     int32_t correction_hz, uint32_t words[GODOX_DSP_WORDS], uint32_t *window_us) {
    if (correction_hz < -250000 || correction_hz > 250000) return false;
    if (!bits || !words || !window_us || (bit_count != 81 && bit_count != 97) ||
        offset_hz % 500000 || offset_hz < -2500000 || offset_hz > 2500000)
        return false;
    for (size_t n = 0; n < bit_count; n++)
        if (bits[n] > 1)
            return false;
    size_t nf = bit_count * 8 + 16, ns = nf + 14;
#if defined(ESP_PLATFORM) && CONFIG_IDF_TARGET_ESP32C3
    #if !GODOX_DSP_FLASH_TABLES
    if (!dsp_tables_ready) {
        const float tauf = 6.283185307f;
        for (int i = 0; i < 1024; i++) {
            long s = lrintf(sinf(tauf * (float)i * (1.0f / 1024.0f)) * 32767.0f);
            sin_q15[i] = (int16_t)s;
        }
        for (int j = 0; j < 17; j++) {
            long p = lrintf((float)dsp_pulse[j] * 32768.0f);
            pulse_q15[j] = p == 32768 ? INT16_MIN : (int16_t)p;
        }
        for (int j = 0; j < 15; j++)
            fir_q15[j] = (int16_t)lrintf((float)dsp_fir[j] * 32768.0f);
        for (int i = 0; i <= 480; i++)
            sinc_q14[i] = (int16_t)lrintf((float)dsp_sinc[i] * 16384.0f);
        dsp_tables_ready = true;
    }
    #endif
    uint32_t phase_u32 = 0;
    for (size_t n = 0; n < nf; n++) {
        int32_t dev_q15 = 0;
        for (int j = 0; j < 17; j++) {
            int k = (int)n - j;
            if (k >= 0 && (k & 7) == 0 && (size_t)(k >> 3) < bit_count) {
                int32_t pulse = pulse_q15[j];
                if ((dsp_profile & 2u) && j == 8) pulse = INT16_MAX;
                dev_q15 += bits[k >> 3] ? -pulse : pulse;
            }
        }
        /* 2^32 / (32768 * 12) == 32768 / 3 exact! */
        phase_u32 += (uint32_t)((dev_q15 * 32768) / 3);
        unsigned idx = (phase_u32 >> 22) & 1023u;
        fr_q15[n] = sin_q15[(idx + 256u) & 1023u];
        fi_q15[n] = sin_q15[idx];
    }
    for (size_t n = 0; n < ns; n++) {
        int32_t acc_r = 0, acc_i = 0;
        for (int j = 0; j < 15; j++) {
            int k = (int)n - j;
            if (k >= 0 && (size_t)k < nf) {
                int32_t h = fir_q15[j];
                acc_r += (int32_t)fr_q15[k] * h;
                acc_i += (int32_t)fi_q15[k] * h;
            }
        }
        sq_r[n] = (int16_t)((acc_r + 32768) >> 16);
        sq_i[n] = (int16_t)((acc_i + 32768) >> 16);
    }
    /* Compensate measured +31.7 ppm (+77 kHz @ 2.4245 GHz) crystal offset on C3 SuperMini. */
    const int32_t freq_hz = offset_hz + correction_hz;
    const uint32_t mix_step = (uint32_t)(int32_t)(((int64_t)freq_hz * 4294967296LL) / 40000000LL);
    uint32_t mix_phase = 0;
    const size_t trim = bit_count == 97 ? 160 : 0, guard = bit_count == 97 ? 80 : 320;
    const size_t length = ns * 20 - 2 * trim;
    if (guard + length > GODOX_DSP_WORDS)
        return false;
    for (size_t n = 0; n < GODOX_DSP_WORDS; n++)
        words[n] = 0;
    int centre = (int)(trim / 20);
    int sub = (int)(trim % 20);
    for (size_t n = 0; n < length; n++) {
        int32_t acc_r = 0, acc_i = 0;
        if (centre >= 12 && centre + 12 < (int)ns) {
            const int16_t *pr = sq_r + (centre - 12);
            const int16_t *pi = sq_i + (centre - 12);
            /* tap = source - k*20 + 240; for sub>0 the first
             * tap is outside [0,480] and must contribute zero. */
            for (int m = sub ? 1 : 0; m < 25; m++) {
                int32_t sc = sinc_q14[480 + sub - 20 * m];
                acc_r += (int32_t)pr[m] * sc;
                acc_i += (int32_t)pi[m] * sc;
            }
        } else {
            int k_lo = centre - 12 < 0 ? 0 : centre - 12;
            int k_hi = centre + 12 >= (int)ns ? (int)ns - 1 : centre + 12;
            int tap = (centre - k_lo) * 20 + sub + 240;
            for (int k = k_lo; k <= k_hi; k++, tap -= 20) {
                if ((unsigned)tap <= 480u) {
                    int32_t sc = sinc_q14[tap];
                    acc_r += (int32_t)sq_r[k] * sc;
                    acc_i += (int32_t)sq_i[k] * sc;
                }
            }
        }
        if (++sub == 20) {
            sub = 0;
            centre++;
        }
        int32_t r14 = (acc_r + 8192) >> 14;
        int32_t i14 = (acc_i + 8192) >> 14;
        unsigned midx = (mix_phase >> 22) & 1023u;
        int32_t mr = sin_q15[(midx + 256u) & 1023u];
        int32_t mi = sin_q15[midx];
        mix_phase += mix_step;
        int32_t rot_r = r14 * mr - i14 * mi; /* Q29, max ~9.5e8 < INT32_MAX */
        int32_t rot_i = r14 * mi + i14 * mr;
        long ri, rq;
        if (dsp_profile & 1u) {
            /* Q29 -> signed DAC codes. Round once, without the legacy
             * 128x attenuation. Wide multiply prevents overflow. */
            ri = (long)(((int64_t)rot_r * dsp_scale + (1LL << 28)) >> 29);
            rq = (long)(((int64_t)rot_i * dsp_scale + (1LL << 28)) >> 29);
        } else {
            ri = (long)((((rot_r >> 7) * 3) + (1 << 21)) >> 22);
            rq = (long)((((rot_i >> 7) * 3) + (1 << 21)) >> 22);
        }
        if (ri < -512 || ri > 511 || rq < -512 || rq > 511)
            return false;
        words[n + guard] = ((uint32_t)ri & 1023u) | (((uint32_t)rq & 1023u) << 10);
    }
#else
    if (correction_hz != 0) return false;
    const double tau = 6.2831853071795864769;
    double phase = 0;
    for (size_t n = 0; n < nf; n++) {
        double deviation = 0;
        for (int j = 0; j < 17; j++) {
            int k = (int)n - j;
            if (k >= 0 && k % 8 == 0 && (size_t)(k / 8) < bit_count)
                deviation += (bits[k / 8] ? -1.0 : 1.0) * dsp_pulse[j];
        }
        phase += tau * deviation / 12.0; // 200kHz / 2MHz / 1.2
        fr[n] = (float)cos(phase);
        fi[n] = (float)sin(phase);
    }
    for (size_t n = 0; n < ns; n++) {
        double r = 0, i = 0;
        for (int j = 0; j < 15; j++) {
            int k = (int)n - j;
            if (k >= 0 && (size_t)k < nf) {
                r += fr[k] * dsp_fir[j];
                i += fi[k] * dsp_fir[j];
            }
        }
        sr[n] = (float)r;
        si[n] = (float)i;
    }
    double mr[80], mi[80];
    for (int n = 0; n < 80; n++) {
        double a = tau * offset_hz * n / 40000000.0;
        mr[n] = cos(a);
        mi[n] = sin(a);
    }
    const size_t trim = bit_count == 97 ? 160 : 0, guard = bit_count == 97 ? 80 : 320;
    const size_t length = ns * 20 - 2 * trim;
    if (guard + length > GODOX_DSP_WORDS)
        return false;
    for (size_t n = 0; n < GODOX_DSP_WORDS; n++)
        words[n] = 0;
    for (size_t n = 0; n < length; n++) {
        size_t source = n + trim;
        int centre = source / 20;
        double r = 0, i = 0;
        for (int k = centre - 12; k <= centre + 12; k++) {
            int tap = (int)source - k * 20 + 240;
            if (k >= 0 && (size_t)k < ns && tap >= 0 && tap <= 480) {
                r += sr[k] * dsp_sinc[tap];
                i += si[k] * dsp_sinc[tap];
            }
        }
        size_t m = n % 80;
        long ri = lrint(384 * (r * mr[m] - i * mi[m])), rq = lrint(384 * (r * mi[m] + i * mr[m]));
        if (ri < -512 || ri > 511 || rq < -512 || rq > 511)
            return false;
        words[n + guard] = ((uint32_t)ri & 1023u) | (((uint32_t)rq & 1023u) << 10);
    }
#endif
    /* Property frames: trim only outer filter transients, keeping all 97
     * symbol centres. Active range 2..397us; software gate 398us <403.2us.
     * This new envelope and RF timing require board validation. */
    *window_us = bit_count == 97 ? 398 : 380;
    return true;
}

bool godox_dsp_generate_corrected(const uint8_t *bits, size_t bit_count, int32_t offset_hz,
                                  int32_t correction_hz, uint32_t words[GODOX_DSP_WORDS],
                                  uint32_t *window_us) {
    return generate(bits, bit_count, offset_hz, correction_hz, words, window_us);
}

bool godox_dsp_generate(const uint8_t *bits, size_t bit_count, int32_t offset_hz,
                        uint32_t words[GODOX_DSP_WORDS], uint32_t *window_us) {
#if defined(ESP_PLATFORM) && CONFIG_IDF_TARGET_ESP32C3
    return generate(bits, bit_count, offset_hz, -77000, words, window_us);
#else
    return generate(bits, bit_count, offset_hz, 0, words, window_us);
#endif
}
