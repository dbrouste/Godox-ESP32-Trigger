/* SPDX-License-Identifier: GPL-3.0-or-later
 * ESP32-C3 arbitrary-IQ playback backend.
 * Verified against ESP-IDF v5.5.x esp32c3 librftest.a (dactrig/adctrig) and libphy.a:
 * - 64 KiB RF SRAM aperture: 0x3fcb0000..0x3fcc0000 (IRAM alias 0x403b0000..0x403c0000)
 * - SRAM ownership register: SENSITIVE_INTERNAL_SRAM_USAGE_3_REG (0x600c1020),
 *   block index 2 + ALLOC_MAC_DUMP bit 3 (0xA)
 * - DAC playback register: 0x60033d64; ADC capture register: 0x60033d5c
 * - Explicit NCO clears after CW setup: 0x60006040, 0x60006044, 0x6000604c bit 18
 */
#include "backend.h"
#include <stdio.h>
#include <inttypes.h>
#include "esp_check.h"
#include "esp_phy_cert_test.h"
#include "esp_phy_init.h"
#include "esp_private/periph_ctrl.h"
#include "esp_rom_sys.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "heap_memory_layout.h"
#include "soc/periph_defs.h"
#include "soc/soc.h"

static portMUX_TYPE gate_mux = portMUX_INITIALIZER_UNLOCKED;

#define BANK_BASE 0x3fca0000u
#define SRAM_BASE 0x3fcb0000u
#define SRAM_END  0x3fcc0000u
#define OWNER     0x600c1020u
#define ADC       0x60033d5cu
#define PLAY      0x60033d64u

SOC_RESERVE_MEMORY_REGION(BANK_BASE, SRAM_END, iq_tx_c3_sram);

extern void rom_pbus_debugmode(void), rom_pbus_workmode(void);
extern void rom_pbus_xpd_tx_on(unsigned, unsigned), rom_pbus_xpd_tx_off(void);
extern void rom_pbus_xpd_rx_off(void);
extern void rom_set_txclk_en(unsigned), rom_set_rxclk_en(unsigned), rom_dac_rate_set(unsigned);
extern void rom_loopback_mode_en(unsigned), rom_set_loopback_gain(unsigned, unsigned, unsigned);
extern void force_txon_mode(unsigned, unsigned, unsigned), stop_tx_tone(unsigned);
extern void set_chanfreq(unsigned, unsigned);

static iq_tx_config_t settings;
void iq_backend_set_channel(unsigned channel) { settings.channel = channel; }

static uint32_t owner_idle;
static bool phy_active, owner_saved, wifi_calibrated;
static const uint32_t rates[] = {40000000, 80000000};
static iq_tx_caps_t caps = {"ESP32-C3", 40000000, 16128, 256, false, rates, 2};

static inline void fence(void)
{
    __asm__ volatile("fence iorw, iorw" ::: "memory");
}

static inline void grant_rf_sram(void)
{
    uint32_t v = (owner_idle & ~15u) | 2u;
    REG_WRITE(OWNER, v);
    REG_WRITE(OWNER, v | 8u);
    fence();
}

static inline void reclaim_cpu_sram(void)
{
    REG_WRITE(OWNER, owner_idle & ~15u);
    fence();
}

const iq_tx_caps_t *iq_backend_caps(void)
{
    return &caps;
}

void iq_backend_set_rate(uint32_t sample_rate_hz)
{
    caps.sample_rate_hz = sample_rate_hz;
}

esp_err_t iq_backend_stop(void)
{
    REG_WRITE(PLAY, 0);
    REG_WRITE(ADC, 0);
    stop_tx_tone(0);
    force_txon_mode(0, 0, 0);
    rom_loopback_mode_en(0);
    rom_pbus_xpd_tx_off();
    rom_pbus_xpd_rx_off();
    rom_set_txclk_en(0);
    rom_set_rxclk_en(0);
    rom_pbus_workmode();
    reclaim_cpu_sram();
    return ESP_OK;
}

esp_err_t iq_backend_init(const iq_tx_config_t *config)
{
    settings = *config;
    if (!wifi_calibrated) {
        wifi_init_config_t wifi = WIFI_INIT_CONFIG_DEFAULT();
        wifi.nvs_enable = false;
        wifi.static_rx_buf_num = 2;
        wifi.dynamic_rx_buf_num = 4;
        wifi.dynamic_tx_buf_num = 4;
        esp_err_t err = esp_wifi_init(&wifi);
        if (err != ESP_OK) return err;
        if ((err = esp_wifi_set_storage(WIFI_STORAGE_RAM)) != ESP_OK ||
            (err = esp_wifi_set_mode(WIFI_MODE_STA)) != ESP_OK ||
            (err = esp_wifi_start()) != ESP_OK ||
            (err = esp_wifi_set_ps(WIFI_PS_NONE)) != ESP_OK) {
            esp_wifi_stop();
            esp_wifi_deinit();
            return err;
        }
        err = esp_wifi_stop();
        esp_err_t deinit_err = esp_wifi_deinit();
        if (err != ESP_OK) return err;
        if (deinit_err != ESP_OK) return deinit_err;
        wifi_calibrated = true;
    }
    esp_wifi_power_domain_on();
    periph_module_enable(PERIPH_WIFI_MODULE);
    esp_phy_enable(PHY_MODEM_WIFI);
    phy_active = true;
    esp_phy_rftest_config(1);
    esp_phy_rftest_init();
    esp_phy_tx_contin_en(false);
    esp_phy_cbw40m_en(false);
    owner_idle = REG_READ(OWNER) & ~15u;
    owner_saved = true;
    return iq_backend_stop();
}

esp_err_t iq_backend_deinit(void)
{
    if (owner_saved) iq_backend_stop();
    if (phy_active) {
        esp_phy_rftest_config(0);
        esp_phy_disable(PHY_MODEM_WIFI);
#if !CONFIG_BT_ENABLED
        periph_module_disable(PERIPH_WIFI_MODULE);
        esp_wifi_power_domain_off();
#endif
        phy_active = false;
    }
    owner_saved = false;
    return ESP_OK;
}

esp_err_t iq_backend_load(const uint32_t *samples, size_t count)
{
    reclaim_cpu_sram();
    volatile uint32_t *dest = (volatile uint32_t *)SRAM_BASE;
    if ((const volatile uint32_t *)samples != dest) {
        for (size_t n = 0; n < count; ++n) {
            dest[n] = samples[n];
        }
    }
    fence();
    return ESP_OK;
}

/* Read-only diagnostic snapshots; never print while RF is active.
 * Register interpretations are provisional, not proof of DAC output. */
static const uint32_t trace_addr[] = {
    PLAY, OWNER, ADC, 0x60006000, 0x600061e4,
    0x60006040, 0x60006044, 0x6000604c
};
static struct {
    const char *stage;
    uint32_t value[8];
} trace_rows[12];
static unsigned trace_count;
static bool trace_on;
static void trace_snapshot(const char *stage)
{
    if (!trace_on || trace_count >= 12) return;
    unsigned row = trace_count++;
    trace_rows[row].stage = stage;
    for (unsigned i = 0; i < 8; ++i)
        trace_rows[row].value[i] = REG_READ(trace_addr[i]);
}
void iq_backend_probe_trace(bool enable)
{
    if (enable) {
        trace_count = 0;
        trace_on = true;
        return;
    }
    trace_on = false;
    puts("REG_BEGIN");
    puts("stage,PLAY,OWNER,ADC,MUX_60006000,MUX_600061e4,NCO_6040,NCO_6044,NCO_604c");
    for (unsigned r = 0; r < trace_count; ++r) {
        printf("%s", trace_rows[r].stage);
        for (unsigned i = 0; i < 8; ++i)
            printf(",%08" PRIx32, trace_rows[r].value[i]);
        puts("");
    }
    puts("REG_END");
    trace_count = 0;
}

static esp_err_t start_impl(size_t count, uint32_t period_us, uint32_t window_us,
                            unsigned repeats, uint32_t gap_us, uint32_t *elapsed_us)
{
    if (period_us) {
        return ESP_ERR_NOT_SUPPORTED;
    }
    unsigned dac_clock = caps.sample_rate_hz == 40000000 ? 1 : 0;
    trace_snapshot("before_channel");
    set_chanfreq(2412 + 5 * (settings.channel - 1), 0);
    trace_snapshot("after_channel");
    stop_tx_tone(0);
    rom_pbus_debugmode();
    rom_set_txclk_en(1);
    rom_dac_rate_set(dac_clock);
    rom_pbus_xpd_tx_on(0, 128);
    rom_set_rxclk_en(1);
    rom_set_loopback_gain(0, 0x104, 128);
    rom_loopback_mode_en(1);
    force_txon_mode(1, 0, 10);
    esp_rom_delay_us(20);
    rom_loopback_mode_en(0);
    trace_snapshot("force_txon");
    esp_phy_wifi_tx_tone(1, settings.channel, settings.rf_backoff_qdb);
    trace_snapshot("vendor_tone");
    rom_set_txclk_en(1);
    rom_set_rxclk_en(0);
    rom_dac_rate_set(dac_clock);
    REG_CLR_BIT(0x60006040, BIT(18));
    REG_CLR_BIT(0x60006044, BIT(18));
    REG_CLR_BIT(0x6000604c, BIT(18));
    trace_snapshot("nco_clear");
    /* C3 start_tx_tone_step() clears 0x60006000[26] and sets 0x600061e4[10] to
     * mux the NCO tone generator into TX; restore both (per C3 stop_tx_tone)
     * so SRAM IQ playback from 0x3fcb0000 drives the TX DAC. */
    REG_SET_BIT(0x60006000, BIT(26));
    REG_CLR_BIT(0x600061e4, BIT(10));
    REG_WRITE(ADC, 0);
    REG_WRITE(PLAY, 0);
    trace_snapshot("mux_set");
    grant_rf_sram();
    trace_snapshot("sram_grant");
    uint32_t control = (uint32_t)count | (((uint32_t)count & 255u) << 20) | BIT(19);
    if (!dac_clock) {
        control |= BIT(15);
    }
    if (!window_us) {
        REG_WRITE(PLAY, control);
        fence();
        REG_WRITE(PLAY, control | BIT(31));
        fence();
        return ESP_OK;
    }
    /* Let receiver AGC/slicer recover after the vendor CW calibration tone, then
     * transmit the requested number of clean CW-free bursts separated by silent gaps. */
    esp_rom_delay_us(350);
    trace_snapshot("settled");
    int64_t total_begin = esp_timer_get_time();
    for (unsigned rep = 0; rep < repeats; rep++) {
        if (rep > 0 && gap_us) {
            esp_rom_delay_us(gap_us);
        }
        REG_WRITE(PLAY, control);
        fence();
        portENTER_CRITICAL(&gate_mux);
        int64_t b = esp_timer_get_time();
        REG_WRITE(PLAY, control | BIT(31));
        fence();
        trace_snapshot("play_start");
        /* Long diagnostic bursts must not mask interrupts for 20 ms.
         * Keep the existing short-window timing for normal Godox frames.
         * Long windows are best-effort wall-clock gates; IRQ latency can
         * extend them slightly. No other task owns this RF backend. */
        bool long_probe = window_us > 1000;
        if (long_probe) portEXIT_CRITICAL(&gate_mux);
        while ((esp_timer_get_time() - b) < window_us) {
            esp_rom_delay_us(long_probe ? 10 : 1);
        }
        if (long_probe) portENTER_CRITICAL(&gate_mux);
        trace_snapshot("play_end");
        REG_WRITE(PLAY, 0);
        fence();
        portEXIT_CRITICAL(&gate_mux);
    }
    iq_backend_stop();
    trace_snapshot("stopped");
    *elapsed_us = (uint32_t)(esp_timer_get_time() - total_begin);
    return ESP_OK;
}

esp_err_t iq_backend_start(size_t count, uint32_t period_us)
{
    return start_impl(count, period_us, 0, 3, 900, NULL);
}

esp_err_t iq_backend_play_bounded(size_t count, uint32_t window_us, uint32_t *elapsed_us)
{
    return start_impl(count, 0, window_us, 3, 900, elapsed_us);
}

esp_err_t iq_backend_play_bounded_repeated(size_t count, uint32_t window_us,
                                           unsigned repeats, uint32_t gap_us,
                                           uint32_t *elapsed_us)
{
    return start_impl(count, 0, window_us, repeats, gap_us, elapsed_us);
}

esp_err_t iq_backend_probe_prepare(void)
{
    uint32_t elapsed;
    /* The bounded path with zero repeats executes the same setup and
     * 350 us settling delay but never writes the PLAY start bit. */
    return start_impl(16128, 0, 380, 0, 0, &elapsed);
}

uint32_t iq_backend_playback_register(void)
{
    return REG_READ(PLAY);
}
