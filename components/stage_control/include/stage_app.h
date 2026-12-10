/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include "esp_err.h"
#include "stage_core.h"
esp_err_t stage_app_init(bool flash_ok);
esp_err_t stage_app_start(void);
esp_err_t stage_app_legacy_fire(uint32_t gap_ms);
void stage_app_stop(void);
void stage_app_boot(void);
void stage_app_touch(int x, int y);
void stage_app_snapshot(stage_ui_t *s, bool *busy);
esp_err_t stage_app_set(const stage_config_t *config);
esp_err_t stage_app_prepare(void);
void stage_app_displayed(const stage_ui_t *snapshot);
void stage_app_battery_sample(int millivolts, bool valid);
esp_err_t stage_app_scan(void);
esp_err_t stage_app_rx_dump(void);
esp_err_t stage_app_scan_channel(unsigned channel);
esp_err_t stage_app_scan_ex(unsigned channel, unsigned duration_sec, bool stop_on_hit);
esp_err_t stage_app_clear_targets(void);
void stage_app_shutdown(void);
void stage_app_power(void);
bool stage_app_quiescent(void);
esp_err_t stage_app_start_single(bool single_shot);
esp_err_t stage_app_trigger_boot_once(void);
esp_err_t stage_app_start_joint(void);
esp_err_t stage_app_set_joint(const stage_config_t *config);
esp_err_t stage_app_add_target(unsigned ch, unsigned id);
esp_err_t stage_app_remove_target(unsigned index);
esp_err_t stage_app_arm(void);
esp_err_t stage_app_shot(void);
esp_err_t stage_app_disarm(void);
esp_err_t stage_app_sync(void);
esp_err_t stage_app_bshot(void);
esp_err_t stage_app_probe(unsigned ch, unsigned id);
esp_err_t stage_app_probe_range(unsigned ch, unsigned id_lo, unsigned id_hi);
void stage_app_armed_status(bool *armed, uint32_t *last_shot_us);
void stage_app_hotshoe_isr_trigger(int64_t edge_us);
bool stage_app_hotshoe_needs_rearm(void);
void stage_app_hotshoe_rearm(void);
