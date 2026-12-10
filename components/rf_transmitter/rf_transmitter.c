/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "rf_transmitter.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "godox_waveform.h"
#include "iq_tx.h"
#include <stdatomic.h>
__attribute__((weak)) void rf_arbiter_acquire(void) {}
__attribute__((weak)) void rf_arbiter_release(void) {}

static atomic_bool cancel;
static unsigned selected_channel;
static struct {
    atomic_bool initialized;
    atomic_bool fault;
    atomic_uint_least32_t last_window_us;
} state;
void rf_transmitter_request_stop(void) { atomic_store(&cancel, true); }
void rf_transmitter_clear_stop(void) { atomic_store(&cancel, false); }
bool rf_transmitter_cancelled(void) { return atomic_load(&cancel); }
rf_state_t rf_transmitter_state(void) {
    return (rf_state_t){state.initialized, state.fault, state.last_window_us};
}
esp_err_t rf_transmitter_init(void) { return rf_transmitter_init_channel(3); }
esp_err_t rf_transmitter_init_channel(unsigned wifi_channel) {
    if (wifi_channel < 1 || wifi_channel > 13)
        return ESP_ERR_INVALID_ARG;
    if (state.fault)
        return ESP_ERR_INVALID_STATE;
    if (state.initialized) {
        if(selected_channel==wifi_channel) return ESP_OK;
        esp_err_t e=rf_transmitter_stop();
        if(e==ESP_OK) e=iq_tx_set_channel(wifi_channel);
        if(e==ESP_OK) selected_channel=wifi_channel;
        return e;
    }
    if (rf_transmitter_cancelled())
        return ESP_ERR_INVALID_STATE;
    rf_arbiter_acquire();
    ESP_LOGW("rf",
             "RF init; private PHY path, output power uncalibrated. CW preparation on each start");
#if CONFIG_IDF_TARGET_ESP32C3
    const iq_tx_config_t cfg = {.channel = wifi_channel, .rf_backoff_qdb = 12};
#else
    const iq_tx_config_t cfg = {.channel = wifi_channel, .rf_backoff_qdb = 60};
#endif
    esp_err_t err = iq_tx_init(&cfg);
    if (err != ESP_OK) {
        state.fault = true;
        rf_arbiter_release();
        return err;
    }
    state.initialized = true;
    selected_channel = wifi_channel;
    return iq_tx_set_sample_rate(GODOX_SAMPLE_RATE);
}
esp_err_t rf_transmitter_stop(void) {
    if (!state.initialized)
        return state.fault ? ESP_ERR_INVALID_STATE : ESP_OK;
    esp_err_t err = iq_tx_stop();
    if (err != ESP_OK)
        state.fault = true;
    return err;
}
esp_err_t rf_transmitter_release(void) {
    esp_err_t err = rf_transmitter_stop();
    if (state.initialized) {
        esp_err_t release_err = iq_tx_deinit();
        if (err == ESP_OK)
            err = release_err;
        state.initialized = false;
        selected_channel = 0;
        rf_arbiter_release();
    }
    if (err != ESP_OK)
        state.fault = true;
    return err;
}
esp_err_t rf_transmitter_send(const uint32_t *words, size_t count) {
    return rf_transmitter_send_window(words, count, GODOX_WINDOW_US);
}
esp_err_t rf_transmitter_send_window(const uint32_t *words, size_t count, uint32_t window_us) {
    if (!state.initialized || state.fault || rf_transmitter_cancelled())
        return ESP_ERR_INVALID_STATE;
    if (count != GODOX_SAMPLE_COUNT)
        return ESP_ERR_INVALID_SIZE;
    if (window_us < 1 || window_us > 400)
        return ESP_ERR_INVALID_ARG;
    esp_err_t err = iq_tx_load(words, count);
    if (err != ESP_OK) {
        rf_transmitter_stop();
        return err;
    }
    if (rf_transmitter_cancelled())
        return ESP_ERR_INVALID_STATE;
    /* Local backend gates PLAY under a short critical section, after vendor
     * preparation, so no task-switch gap exists between PLAY and its deadline. */
    int64_t begin = esp_timer_get_time();
    uint32_t elapsed = 0;
    err = iq_tx_play_bounded(window_us, &elapsed);
    state.last_window_us = elapsed;
    if (err != ESP_OK) {
        rf_transmitter_stop();
        return err;
    }
    ESP_LOGD("rf", "start+PLAY+stop wall duration=%lld us", esp_timer_get_time() - begin);
    ESP_LOGD("rf", "PLAY+cleanup=%lu us; gate=%lu us; loop=403.2 us (not an on-air loop count)",
             (unsigned long)state.last_window_us, (unsigned long)window_us);
    return rf_transmitter_cancelled() ? ESP_ERR_INVALID_STATE : ESP_OK;
}

#if CONFIG_IDF_TARGET_ESP32C3
#include "esp_phy_cert_test.h"
#include "soc/soc.h"
extern void rom_pbus_debugmode(void), rom_pbus_workmode(void);
extern void rom_pbus_xpd_tx_on(unsigned, unsigned), rom_pbus_xpd_rx_on(unsigned);
extern void rom_set_txclk_en(unsigned), rom_set_rxclk_en(unsigned), rom_dac_rate_set(unsigned);
extern void rom_loopback_mode_en(unsigned), rom_set_loopback_gain(unsigned, unsigned, unsigned);
extern void force_txon_mode(unsigned, unsigned, unsigned), stop_tx_tone(unsigned);
extern void set_chanfreq(unsigned, unsigned);
extern void ram_iq_est_enable(unsigned, unsigned);
extern void rom_iq_est_disable(void);
#endif

esp_err_t rf_transmitter_self_check(void) {
#if !CONFIG_IDF_TARGET_ESP32C3
    return ESP_ERR_NOT_SUPPORTED;
#else
    rf_transmitter_clear_stop();
    esp_err_t err = rf_transmitter_init_channel(4);
    if (err != ESP_OK)
        return err;
    uint32_t *buf = (uint32_t *)0x3fca0000u;
    static const int16_t cos16[16] = {240,  222,  170,  92,  0,   -92, -170, -222,
                                      -240, -222, -170, -92, 0,   92,  170,  222};
    static const int16_t sin16[16] = {0,   92,  170, 222, 240, 222, 170, 92,
                                      0,   -92, -170, -222, -240, -222, -170, -92};
    static const uint32_t modes[] = {0x0u, 0x2u, 0x8u, 0xAu};
    uint32_t owner_base = REG_READ(0x600c1020u) & ~15u;
    for (int pat = 0; pat < 2; pat++) {
        for (size_t i = 0; i < GODOX_SAMPLE_COUNT; i++)
            buf[i] = pat ? iq_tx_pack(cos16[i & 15], sin16[i & 15]) : 0u;
        for (unsigned m = 0; m < sizeof(modes) / sizeof(modes[0]); m++) {
            (void)iq_tx_stop();
            REG_WRITE(0x600c1020u, owner_base);
            __asm__ volatile("fence iorw, iorw" ::: "memory");
            (void)iq_tx_load(buf, GODOX_SAMPLE_COUNT);
            set_chanfreq(2427, 0);
            stop_tx_tone(0);
            esp_phy_wifi_tx_tone(1, 4, 60);
            REG_CLR_BIT(0x60006040, BIT(18));
            REG_CLR_BIT(0x60006044, BIT(18));
            REG_CLR_BIT(0x6000604c, BIT(18));
            rom_pbus_debugmode();
            rom_set_txclk_en(1);
            rom_dac_rate_set(1);
            rom_pbus_xpd_tx_on(0, 128);
            rom_pbus_xpd_rx_on(1);
            rom_set_rxclk_en(1);
            rom_set_loopback_gain(0, 0x104, 128);
            rom_loopback_mode_en(1);
            force_txon_mode(1, 0, 10);
            esp_rom_delay_us(20);
            REG_WRITE(0x60033d5cu, 0);
            REG_WRITE(0x60033d64u, 0);
            REG_WRITE(0x600c1020u, owner_base | modes[m]);
            __asm__ volatile("fence iorw, iorw" ::: "memory");
            /* 1) One-shot (BIT(19)=0): check BIT(18) at 50us (running) and 500us (>403.2us, done) */
            uint32_t ctrl_one = (uint32_t)GODOX_SAMPLE_COUNT |
                                (((uint32_t)GODOX_SAMPLE_COUNT & 255u) << 20);
            REG_WRITE(0x60033d64u, ctrl_one);
            REG_WRITE(0x60033d64u, ctrl_one | BIT(31));
            esp_rom_delay_us(50);
            uint32_t p50 = REG_READ(0x60033d64u);
            esp_rom_delay_us(450);
            uint32_t p500 = REG_READ(0x60033d64u);
            REG_WRITE(0x60033d64u, 0);
            /* 2) Continuous loop (BIT(19)=1): measure internal loopback IQ power */
            uint32_t ctrl_loop = ctrl_one | BIT(19);
            REG_WRITE(0x60033d64u, ctrl_loop);
            REG_WRITE(0x60033d64u, ctrl_loop | BIT(31));
            esp_rom_delay_us(30);
            ram_iq_est_enable(1, 1024);
            uint32_t r48 = REG_READ(0x60006148u), r4c = REG_READ(0x6000614cu);
            uint32_t r50 = REG_READ(0x60006150u), r54 = REG_READ(0x60006154u);
            uint32_t play_loop = REG_READ(0x60033d64u);
            rom_iq_est_disable();
            REG_WRITE(0x60033d64u, 0);
            REG_WRITE(0x600c1020u, owner_base);
            __asm__ volatile("fence iorw, iorw" ::: "memory");
            printf("TXCHECK pat=%s owner=0x%lx play_loop=0x%08lx p50=0x%08lx p500=0x%08lx "
                   "est=%08lx/%08lx/%08lx/%08lx\n",
                   pat ? "TONE" : "ZERO", (unsigned long)modes[m], (unsigned long)play_loop,
                   (unsigned long)p50, (unsigned long)p500, (unsigned long)r48, (unsigned long)r4c,
                   (unsigned long)r50, (unsigned long)r54);
        }
    }
    return rf_transmitter_release();
#endif
}
