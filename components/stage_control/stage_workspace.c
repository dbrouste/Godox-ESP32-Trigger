/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "stage_workspace.h"
#include "godox_dsp.h"
#ifdef ESP_PLATFORM
#include "sdkconfig.h"
#endif
uint32_t *stage_wave_workspace(void) {
#ifdef ESP_PLATFORM
#if CONFIG_IDF_TARGET_ESP32C3
    return (uint32_t *)0x3fcb0000u;
#else
    return (uint32_t *)0x3fcd0000u;
#endif
#else
    static uint32_t words[GODOX_DSP_WORDS];
    return words;
#endif
}
