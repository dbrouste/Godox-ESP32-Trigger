/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "rf_reference.h"
#include "esp_event.h"
#include "esp_wifi.h"
#include "esp_phy_cert_test.h"
#include "esp_phy_init.h"
#include "esp_private/periph_ctrl.h"
#include "soc/periph_defs.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdio.h>
#include <string.h>

static bool wifi_initialized, wifi_started, cert_active;
static unsigned active_channel;
static const unsigned backoff_qdb = 48;

esp_err_t rf_reference_stop(void) {
    if (cert_active) {
        esp_phy_wifi_tx_tone(0, active_channel, backoff_qdb);
        esp_phy_test_start_stop(0);
        esp_phy_rftest_config(0);
        esp_phy_disable(PHY_MODEM_WIFI);
#if !CONFIG_BT_ENABLED
        periph_module_disable(PERIPH_WIFI_MODULE);
        esp_wifi_power_domain_off();
#endif
        cert_active = false;
    }
    esp_err_t e = ESP_OK;
    if (wifi_started) {
        e = esp_wifi_stop();
        if (e != ESP_OK) return e;
        wifi_started = false;
    }
    if (wifi_initialized) {
        e = esp_wifi_deinit();
        if (e == ESP_OK) wifi_initialized = false;
    }
    return e;
}

static esp_err_t start_wifi_driver(wifi_mode_t mode, unsigned channel) {
    esp_err_t e = esp_event_loop_create_default();
    if (e != ESP_OK && e != ESP_ERR_INVALID_STATE) return e;
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    cfg.nvs_enable = false;
    cfg.static_rx_buf_num = 2;
    cfg.dynamic_rx_buf_num = 4;
    cfg.dynamic_tx_buf_num = 4;
    e = esp_wifi_init(&cfg);
    if (e != ESP_OK) return e;
    wifi_initialized = true;
    if ((e = esp_wifi_set_storage(WIFI_STORAGE_RAM)) != ESP_OK ||
        (e = esp_wifi_set_mode(mode)) != ESP_OK) return e;
    if (mode == WIFI_MODE_AP) {
        wifi_config_t ap = {0};
        snprintf((char *)ap.ap.ssid, sizeof(ap.ap.ssid), "Godox-RF-test-%u", channel);
        memcpy(ap.ap.password, "RFtest-only-2026", sizeof("RFtest-only-2026"));
        ap.ap.channel = channel;
        ap.ap.authmode = WIFI_AUTH_WPA2_PSK;
        ap.ap.max_connection = 1;
        ap.ap.ssid_hidden = 0;
        ap.ap.beacon_interval = 100;
        if ((e = esp_wifi_set_config(WIFI_IF_AP, &ap)) != ESP_OK ||
            (e = esp_wifi_set_bandwidth(WIFI_IF_AP, WIFI_BW_HT20)) != ESP_OK) return e;
    }
    e = esp_wifi_start();
    if (e != ESP_OK) return e;
    wifi_started = true;
    if (mode == WIFI_MODE_AP) {
        uint8_t actual;
        wifi_second_chan_t secondary;
        if ((e = esp_wifi_set_max_tx_power(28)) != ESP_OK ||
            (e = esp_wifi_get_channel(&actual, &secondary)) != ESP_OK) return e;
        printf("WIFI requested=%u actual=%u secondary=%u\n", channel, actual, (unsigned)secondary);
        if (actual != channel) return ESP_FAIL;
    }
    return ESP_OK;
}

esp_err_t rf_reference_start(bool cw, unsigned channel) {
    if (channel < 1 || channel > 11) return ESP_ERR_INVALID_ARG;
    if (wifi_initialized || cert_active) return ESP_ERR_INVALID_STATE;
    active_channel = channel;
    esp_err_t e = start_wifi_driver(cw ? WIFI_MODE_STA : WIFI_MODE_AP, channel);
    if (e != ESP_OK) {
        rf_reference_stop();
        return e;
    }
    if (!cw) return ESP_OK;
    /* Calibrate via stock Wi-Fi, then release its ownership before
     * entering vendor certification mode. No Sakura backend setup. */
    e = rf_reference_stop();
    if (e != ESP_OK) return e;
    esp_wifi_power_domain_on();
    periph_module_enable(PERIPH_WIFI_MODULE);
    esp_phy_enable(PHY_MODEM_WIFI);
    esp_phy_rftest_config(1);
    esp_phy_rftest_init();
    esp_phy_tx_contin_en(false);
    esp_phy_cbw40m_en(false);
    cert_active = true;
    return ESP_OK;
}

esp_err_t rf_reference_pulse(void) {
    if (wifi_started && !cert_active) return ESP_OK; /* AP beacons autonomously */
    if (!cert_active) return ESP_ERR_INVALID_STATE;
    esp_phy_test_start_stop(3);
    esp_phy_wifi_tx_tone(1, active_channel, backoff_qdb);
    vTaskDelay(pdMS_TO_TICKS(20));
    esp_phy_wifi_tx_tone(0, active_channel, backoff_qdb);
    esp_phy_test_start_stop(0);
    return ESP_OK;
}
