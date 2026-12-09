/* SPDX-License-Identifier: GPL-3.0-or-later
 * NimBLE GATT control service + RF coexistence arbiter + C3 SuperMini onboard IO.
 *
 * Service UUID:         474f4458-5333-4333-8000-00805f9b34fb
 * Command Write UUID:   474f4458-5333-4333-8001-00805f9b34fb
 * Status Read/Notify:   474f4458-5333-4333-8002-00805f9b34fb
 * Targets Read UUID:    474f4458-5333-4333-8003-00805f9b34fb
 */
#include "remote_ctrl.h"
#include "sdkconfig.h"
#include "driver/gpio.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "soc/gpio_reg.h"
#include "soc/soc.h"
#include "stage_app.h"
#include <stdatomic.h>
#include <string.h>

static const char *TAG = "ble_ctrl";
static QueueHandle_t ble_cmd_q;

#if CONFIG_BT_NIMBLE_ENABLED
#include "host/ble_att.h"
#include "host/ble_hs.h"
#include "host/ble_uuid.h"
#include "host/util/util.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"

#define BLE_DEVICE_NAME "Godox-C3"
#define MAX_BLE_CONNS   3

static SemaphoreHandle_t ble_mux;
static bool ble_initialized;
static atomic_bool ble_running;
static atomic_bool conn_active;
static atomic_bool fast_ble_no_ack;
static uint16_t conn_handles[MAX_BLE_CONNS] = {
    BLE_HS_CONN_HANDLE_NONE, BLE_HS_CONN_HANDLE_NONE, BLE_HS_CONN_HANDLE_NONE};
static uint8_t own_addr_type;
static uint16_t status_val_handle;
static char last_reply[32] = "READY";

static unsigned count_active_conns(void) {
    unsigned n = 0;
    for (unsigned i = 0; i < MAX_BLE_CONNS; i++) {
        if (conn_handles[i] != BLE_HS_CONN_HANDLE_NONE)
            n++;
    }
    return n;
}

static const ble_uuid128_t svc_uuid =
    BLE_UUID128_INIT(0xfb, 0x34, 0x9b, 0x5f, 0x80, 0x00, 0x00, 0x80,
                     0x33, 0x43, 0x33, 0x53, 0x58, 0x44, 0x4f, 0x47);
static const ble_uuid128_t cmd_chr_uuid =
    BLE_UUID128_INIT(0xfb, 0x34, 0x9b, 0x5f, 0x80, 0x00, 0x01, 0x80,
                     0x33, 0x43, 0x33, 0x53, 0x58, 0x44, 0x4f, 0x47);
static const ble_uuid128_t status_chr_uuid =
    BLE_UUID128_INIT(0xfb, 0x34, 0x9b, 0x5f, 0x80, 0x00, 0x02, 0x80,
                     0x33, 0x43, 0x33, 0x53, 0x58, 0x44, 0x4f, 0x47);
static const ble_uuid128_t targets_chr_uuid =
    BLE_UUID128_INIT(0xfb, 0x34, 0x9b, 0x5f, 0x80, 0x00, 0x03, 0x80,
                     0x33, 0x43, 0x33, 0x53, 0x58, 0x44, 0x4f, 0x47);

static void start_advertising(void);

static int gatt_access_cb(uint16_t conn_handle, uint16_t attr_handle,
                          struct ble_gatt_access_ctxt *ctxt, void *arg) {
    (void)conn_handle;
    (void)attr_handle;
    uintptr_t which = (uintptr_t)arg;

    if (which == 1 && ctxt->op == BLE_GATT_ACCESS_OP_WRITE_CHR) {
        uint16_t pkt_len = OS_MBUF_PKTLEN(ctxt->om);
        if (pkt_len == 0 || pkt_len >= 95)
            return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
        char cmd[96] = {0};
        uint16_t copied = 0;
        if (ble_hs_mbuf_to_flat(ctxt->om, cmd, sizeof(cmd) - 1, &copied) != 0)
            return BLE_ATT_ERR_UNLIKELY;
        cmd[copied] = '\0';
        if (ble_cmd_q) {
            (void)xQueueSend(ble_cmd_q, cmd, 0);
        }
        return 0;
    }
    if (which == 1 && ctxt->op == BLE_GATT_ACCESS_OP_READ_CHR) {
        return os_mbuf_append(ctxt->om, last_reply, strlen(last_reply)) == 0
                   ? 0
                   : BLE_ATT_ERR_INSUFFICIENT_RES;
    }
    if (which == 2 && ctxt->op == BLE_GATT_ACCESS_OP_READ_CHR) {
        static char status_json[512];
        int len = remote_ctrl_status_json(status_json, sizeof(status_json));
        return os_mbuf_append(ctxt->om, status_json, (uint16_t)len) == 0
                   ? 0
                   : BLE_ATT_ERR_INSUFFICIENT_RES;
    }
    if (which == 3 && ctxt->op == BLE_GATT_ACCESS_OP_READ_CHR) {
        static char targets_json[640];
        int len = remote_ctrl_targets_json(targets_json, sizeof(targets_json));
        return os_mbuf_append(ctxt->om, targets_json, (uint16_t)len) == 0
                   ? 0
                   : BLE_ATT_ERR_INSUFFICIENT_RES;
    }
    return BLE_ATT_ERR_UNLIKELY;
}

static const struct ble_gatt_svc_def gatt_svcs[] = {
    {
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = &svc_uuid.u,
        .characteristics =
            (struct ble_gatt_chr_def[]){
                {
                    .uuid = &cmd_chr_uuid.u,
                    .access_cb = gatt_access_cb,
                    .arg = (void *)(uintptr_t)1,
                    .flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_WRITE |
                             BLE_GATT_CHR_F_WRITE_NO_RSP,
                },
                {
                    .uuid = &status_chr_uuid.u,
                    .access_cb = gatt_access_cb,
                    .arg = (void *)(uintptr_t)2,
                    .val_handle = &status_val_handle,
                    .flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_NOTIFY,
                },
                {
                    .uuid = &targets_chr_uuid.u,
                    .access_cb = gatt_access_cb,
                    .arg = (void *)(uintptr_t)3,
                    .flags = BLE_GATT_CHR_F_READ,
                },
                {0},
            },
    },
    {0},
};

static int gap_event_cb(struct ble_gap_event *event, void *arg) {
    (void)arg;
    switch (event->type) {
    case BLE_GAP_EVENT_CONNECT:
        if (event->connect.status == 0) {
            for (unsigned i = 0; i < MAX_BLE_CONNS; i++) {
                if (conn_handles[i] == BLE_HS_CONN_HANDLE_NONE) {
                    conn_handles[i] = event->connect.conn_handle;
                    break;
                }
            }
            unsigned active = count_active_conns();
            atomic_store(&conn_active, active > 0);
            ESP_LOGI(TAG, "BLE client connected (handle=%u, active=%u/%u)",
                     event->connect.conn_handle, active, MAX_BLE_CONNS);
            if (atomic_load(&ble_running) && active < MAX_BLE_CONNS)
                start_advertising();
        } else {
            atomic_store(&conn_active, count_active_conns() > 0);
            if (atomic_load(&ble_running))
                start_advertising();
        }
        return 0;
    case BLE_GAP_EVENT_DISCONNECT:
        for (unsigned i = 0; i < MAX_BLE_CONNS; i++) {
            if (conn_handles[i] == event->disconnect.conn.conn_handle)
                conn_handles[i] = BLE_HS_CONN_HANDLE_NONE;
        }
        {
            unsigned active = count_active_conns();
            atomic_store(&conn_active, active > 0);
            ESP_LOGI(TAG, "BLE client disconnected (handle=%u, reason=%d, active=%u)",
                     event->disconnect.conn.conn_handle, event->disconnect.reason, active);
        }
        if (atomic_load(&ble_running))
            start_advertising();
        return 0;
    case BLE_GAP_EVENT_ADV_COMPLETE:
        if (atomic_load(&ble_running) && count_active_conns() < MAX_BLE_CONNS)
            start_advertising();
        return 0;
    default:
        return 0;
    }
}

static void start_advertising(void) {
    struct ble_hs_adv_fields fields = {0};
    fields.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    fields.name = (const uint8_t *)BLE_DEVICE_NAME;
    fields.name_len = strlen(BLE_DEVICE_NAME);
    fields.name_is_complete = 1;
    fields.uuids128 = (ble_uuid128_t *)&svc_uuid;
    fields.num_uuids128 = 1;
    fields.uuids128_is_complete = 1;

    int rc = ble_gap_adv_set_fields(&fields);
    if (rc != 0) {
        ESP_LOGE(TAG, "ble_gap_adv_set_fields rc=%d", rc);
        return;
    }
    struct ble_gap_adv_params adv = {0};
    adv.conn_mode = BLE_GAP_CONN_MODE_UND;
    adv.disc_mode = BLE_GAP_DISC_MODE_GEN;
    adv.itvl_min = 0x20; // 20 ms fast discovery/reconnect
    adv.itvl_max = 0x38; // 35 ms
    rc = ble_gap_adv_start(own_addr_type, NULL, BLE_HS_FOREVER, &adv, gap_event_cb, NULL);
    if (rc != 0 && rc != BLE_HS_EALREADY)
        ESP_LOGE(TAG, "ble_gap_adv_start rc=%d", rc);
}

static void on_ble_reset(int reason) { ESP_LOGW(TAG, "NimBLE reset reason=%d", reason); }

static void on_ble_sync(void) {
    if (ble_hs_util_ensure_addr(0) != 0)
        return;
    if (ble_hs_id_infer_auto(0, &own_addr_type) != 0)
        return;
    start_advertising();
    ESP_LOGI(TAG, "Advertising as '%s'", BLE_DEVICE_NAME);
}

static void ble_host_task(void *param) {
    (void)param;
    nimble_port_run();
    nimble_port_freertos_deinit();
}

static esp_err_t ble_start_locked(void) {
    if (atomic_load(&ble_running))
        return ESP_OK;
    for (unsigned i = 0; i < MAX_BLE_CONNS; i++)
        conn_handles[i] = BLE_HS_CONN_HANDLE_NONE;
    atomic_store(&conn_active, false);
    esp_err_t err = nimble_port_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "nimble_port_init failed: %s", esp_err_to_name(err));
        return err;
    }
    ble_hs_cfg.reset_cb = on_ble_reset;
    ble_hs_cfg.sync_cb = on_ble_sync;
    ble_att_set_preferred_mtu(512);
    ble_svc_gap_init();
    ble_svc_gatt_init();
    (void)ble_svc_gap_device_name_set(BLE_DEVICE_NAME);
    if (ble_gatts_count_cfg(gatt_svcs) != 0 || ble_gatts_add_svcs(gatt_svcs) != 0) {
        (void)nimble_port_deinit();
        return ESP_FAIL;
    }
    atomic_store(&ble_running, true);
    nimble_port_freertos_init(ble_host_task);
    return ESP_OK;
}

static void ble_stop_locked(void) {
    if (!atomic_load(&ble_running))
        return;
    bool skip_delay = atomic_exchange(&fast_ble_no_ack, false);
    if (!skip_delay && atomic_load(&conn_active)) {
        // Allow ATT write response ACK to leave the radio before stopping BLE.
        vTaskDelay(pdMS_TO_TICKS(35));
    }
    atomic_store(&ble_running, false);
    if (nimble_port_stop() == 0) {
        (void)nimble_port_deinit();
    }
    for (unsigned i = 0; i < MAX_BLE_CONNS; i++)
        conn_handles[i] = BLE_HS_CONN_HANDLE_NONE;
    atomic_store(&conn_active, false);
    ESP_LOGI(TAG, "BLE suspended for exclusive SDR RF operation");
}

void rf_arbiter_acquire(void) {
    if (!ble_mux || !ble_initialized)
        return;
    xSemaphoreTake(ble_mux, portMAX_DELAY);
    ble_stop_locked();
    xSemaphoreGive(ble_mux);
}

void rf_arbiter_release(void) {
    if (!ble_mux || !ble_initialized)
        return;
    xSemaphoreTake(ble_mux, portMAX_DELAY);
    esp_err_t err = ble_start_locked();
    xSemaphoreGive(ble_mux);
    if (err == ESP_OK)
        ESP_LOGI(TAG, "SDR RF released; BLE advertising resumed");
}
#endif /* CONFIG_BT_NIMBLE_ENABLED */

#if !CONFIG_STAGE_UI_ENABLED
#define HOTSHOE_SYNC_GPIO GPIO_NUM_4 /* Camera Hotshoe X-Sync center pin (active-low to GND) */
#if CONFIG_IDF_TARGET_ESP32C3
#define HEADLESS_BOOT_GPIO GPIO_NUM_9
#define HEADLESS_LED_GPIO  GPIO_NUM_8 /* C3 SuperMini blue LED, active-low */
#else
#define HEADLESS_BOOT_GPIO GPIO_NUM_0
#define HEADLESS_LED_GPIO  (-1)
#endif

static IRAM_ATTR void hotshoe_gpio_isr(void *arg) {
    (void)arg;
    if ((REG_READ(GPIO_IN_REG) & (1U << HOTSHOE_SYNC_GPIO)) == 0) {
        stage_app_hotshoe_isr_trigger(esp_timer_get_time());
    }
}

static void headless_io_task(void *arg) {
    (void)arg;
    static stage_ui_t io_snap;
    static char queued_cmd[96];
    bool btn_down = false, btn_long_fired = false;
    unsigned down_ticks = 0, high_ticks = 4, hs_high_ticks = 0;
    unsigned tick = 0, led_pulse = 0, armed_wink = 0, last_armed_sent = 0;
    bool was_armed = false;
#if CONFIG_BT_NIMBLE_ENABLED
    unsigned last_hash = 0;
#endif
    for (;;) {
        if (ble_cmd_q && xQueueReceive(ble_cmd_q, queued_cmd, 0) == pdTRUE) {
            bool is_fast_bshot = !strncasecmp(queued_cmd, "bshot", 5) ||
                                 !strncasecmp(queued_cmd, "probe", 5) ||
                                 !strncasecmp(queued_cmd, "prange", 6) ||
                                 (!strncasecmp(queued_cmd, "b", 1) && (queued_cmd[1] == '\0' || queued_cmd[1] == ' '));
            bool triggers_rf = is_fast_bshot ||
                               !strncasecmp(queued_cmd, "sync", 4) ||
                               !strncasecmp(queued_cmd, "once", 4) ||
                               !strncasecmp(queued_cmd, "single", 6) ||
                               !strncasecmp(queued_cmd, "stage", 5) ||
                               !strncasecmp(queued_cmd, "joint", 5) ||
                               !strncasecmp(queued_cmd, "scan", 4) ||
                               !strncasecmp(queued_cmd, "bscan", 5) ||
                               !strncasecmp(queued_cmd, "arm", 3);
#if CONFIG_BT_NIMBLE_ENABLED
            if (is_fast_bshot) {
                atomic_store(&fast_ble_no_ack, true);
            } else if (triggers_rf) {
                /* Let BLE ATT ACK leave the radio before suspending NimBLE for RF. */
                vTaskDelay(pdMS_TO_TICKS(20));
            }
#endif
            led_pulse = 8;
            do {
                remote_ctrl_exec(queued_cmd, last_reply, sizeof(last_reply));
            } while (!triggers_rf && ble_cmd_q && xQueueReceive(ble_cmd_q, queued_cmd, 0) == pdTRUE);
        }

        bool armed = false, busy = false;
        stage_app_snapshot(&io_snap, &busy);
        stage_app_armed_status(&armed, NULL);

        if (armed) {
            if (!was_armed) {
                last_armed_sent = io_snap.sent;
            } else if (io_snap.sent != last_armed_sent) {
                last_armed_sent = io_snap.sent;
                armed_wink = 6; /* Crisp 60ms LED wink on every hotshoe shutter trigger */
            }
            if (stage_app_hotshoe_needs_rearm()) {
                if (gpio_get_level(HOTSHOE_SYNC_GPIO) != 0) {
                    if (++hs_high_ticks >= 2) {
                        hs_high_ticks = 0;
                        stage_app_hotshoe_rearm();
                    }
                } else {
                    hs_high_ticks = 0;
                }
            } else {
                hs_high_ticks = 0;
            }
        } else {
            hs_high_ticks = 0;
            armed_wink = 0;
        }
        was_armed = armed;

        /* BOOT button (GPIO9):
         * - Short tap (<550ms): toggle Hotshoe Armed Mode <-> BLE Parameter Mode
         * - Long hold (>=550ms): fire Test Flash immediately */
        bool level_low = gpio_get_level(HEADLESS_BOOT_GPIO) == 0;
        if (level_low) {
            high_ticks = 0;
            if (!btn_down && down_ticks == 0) {
                btn_down = true;
                btn_long_fired = false;
                down_ticks = 1;
            } else if (btn_down) {
                if (down_ticks < 1000)
                    down_ticks++;
                if (!btn_long_fired && down_ticks >= 55) {
                    btn_long_fired = true;
                    led_pulse = 12;
                    if (armed) {
                        (void)stage_app_shot();
                    } else if (!busy) {
                        (void)stage_app_trigger_boot_once();
                    }
                }
            }
        } else {
            if (btn_down) {
                if (++high_ticks >= 3) {
                    bool tap = !btn_long_fired && down_ticks >= 2;
                    btn_down = false;
                    down_ticks = 0;
                    if (tap) {
                        led_pulse = 10;
                        if (armed) {
                            (void)stage_app_disarm();
                        } else if (busy) {
                            if (io_snap.scanning || io_snap.run.count > 1) {
                                stage_app_stop();
                            }
                        } else {
                            (void)stage_app_arm();
                        }
                    }
                }
            } else {
                down_ticks = 0;
            }
        }

#if HEADLESS_LED_GPIO >= 0
        if (armed) {
            if (armed_wink > 0) {
                armed_wink--;
                gpio_set_level(HEADLESS_LED_GPIO, 1); // Brief OFF wink on hotshoe flash
            } else {
                gpio_set_level(HEADLESS_LED_GPIO, 0); // Solid ON when hotshoe armed
            }
        } else if (led_pulse > 0) {
            led_pulse--;
            gpio_set_level(HEADLESS_LED_GPIO, 0); // Crisp 100ms ON pulse per BOOT/BLE action
        } else if (busy) {
            gpio_set_level(HEADLESS_LED_GPIO, (tick / 6) & 1); // Blink during multi-shot/scan
        } else {
            gpio_set_level(HEADLESS_LED_GPIO, 1); // OFF when idle in BLE mode
        }
#endif

#if CONFIG_BT_NIMBLE_ENABLED
        if ((tick % 20) == 0 && atomic_load(&ble_running) && atomic_load(&conn_active)) {
            unsigned h = (unsigned)busy | ((unsigned)armed << 1) |
                         ((unsigned)io_snap.cache_ready << 2) | ((unsigned)io_snap.preparing << 3) |
                         (io_snap.config.ch << 4) | (io_snap.config.group << 10) |
                         (io_snap.config.power << 13) | (io_snap.sent << 16) |
                         ((unsigned)io_snap.mode << 24);
            if (h != last_hash) {
                last_hash = h;
                ble_gatts_chr_updated(status_val_handle);
            }
        }
#endif
        tick++;
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}
#endif /* !CONFIG_STAGE_UI_ENABLED */

esp_err_t remote_ctrl_init(void) {
#if !CONFIG_STAGE_UI_ENABLED
    gpio_config_t in_cfg = {
        .pin_bit_mask = 1ULL << HEADLESS_BOOT_GPIO,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
    };
    (void)gpio_config(&in_cfg);

    gpio_config_t hs_cfg = {
        .pin_bit_mask = 1ULL << HOTSHOE_SYNC_GPIO,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_NEGEDGE,
    };
    (void)gpio_config(&hs_cfg);
    esp_err_t isr_err = gpio_install_isr_service(ESP_INTR_FLAG_IRAM);
    if (isr_err == ESP_OK || isr_err == ESP_ERR_INVALID_STATE) {
        (void)gpio_isr_handler_add(HOTSHOE_SYNC_GPIO, hotshoe_gpio_isr, NULL);
    } else {
        ESP_LOGE(TAG, "gpio_install_isr_service failed: %s", esp_err_to_name(isr_err));
    }
    ESP_LOGI(TAG, "Hotshoe X-Sync input ready on GPIO%d (falling-edge to GND); BOOT=GPIO%d toggles mode",
             HOTSHOE_SYNC_GPIO, HEADLESS_BOOT_GPIO);

#if HEADLESS_LED_GPIO >= 0
    gpio_set_level(HEADLESS_LED_GPIO, 1);
    gpio_config_t led_cfg = {
        .pin_bit_mask = 1ULL << HEADLESS_LED_GPIO,
        .mode = GPIO_MODE_OUTPUT,
    };
    (void)gpio_config(&led_cfg);
#endif
    (void)xTaskCreatePinnedToCore(headless_io_task, "headless_io", 4096, NULL, 4, NULL, 0);
#endif

#if CONFIG_BT_NIMBLE_ENABLED
    ble_cmd_q = xQueueCreate(8, 96);
    ble_mux = xSemaphoreCreateMutex();
    if (!ble_mux || !ble_cmd_q)
        return ESP_ERR_NO_MEM;
    ble_initialized = true;
    xSemaphoreTake(ble_mux, portMAX_DELAY);
    esp_err_t err = ble_start_locked();
    xSemaphoreGive(ble_mux);
    return err;
#else
    return ESP_OK;
#endif
}
