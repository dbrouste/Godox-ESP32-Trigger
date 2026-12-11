/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#define GODOX_DSP_WORDS 16128
/* C3 experimental DSP: A=0, B=1 scale, C=2 Gaussian, D=3 both.
 * scale 1..384 applies only to B/D. A is the boot default. */
bool godox_dsp_set_profile(unsigned profile, unsigned scale);
/* No heap, GPIO or RF. Single caller; scratch storage is shared. */
bool godox_dsp_generate(const uint8_t *bits, size_t bit_count, int32_t offset_hz,
                        uint32_t words[GODOX_DSP_WORDS], uint32_t *window_us);
/* C3: explicit signed carrier correction, +/-250 kHz. Other targets accept 0 only. */
bool godox_dsp_generate_corrected(const uint8_t *bits, size_t bit_count, int32_t offset_hz,
                                  int32_t correction_hz, uint32_t words[GODOX_DSP_WORDS],
                                  uint32_t *window_us);
