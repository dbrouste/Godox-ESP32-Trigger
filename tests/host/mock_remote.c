/* SDK and stage-worker stand-ins for the real remote_cmd.c host tests. */
#include "esp_app_desc.h"
#include "esp_system.h"
#include "rf_transmitter.h"
#include "stage_app.h"
#include <string.h>

static stage_ui_t snapshot;
static bool worker_busy, hotshoe_armed;
static uint32_t shot_us;
static rf_state_t radio;
static esp_app_desc_t description;
static esp_reset_reason_t reset_reason;
static int64_t uptime_us;
static esp_err_t command_result;
static unsigned arm_calls;

void mock_remote_reset(void) {
    memset(&snapshot, 0, sizeof(snapshot));
    snapshot.config = (stage_config_t){1000, 10, 8, 0, 0, 1};
    snapshot.joint = snapshot.config;
    snapshot.cache_ready = true;
    worker_busy = hotshoe_armed = false;
    shot_us = arm_calls = 0;
    radio = (rf_state_t){false, false, 0};
    memset(&description, 0, sizeof(description));
    strcpy(description.version, "0.7.0-c3-diag");
    reset_reason = ESP_RST_POWERON;
    uptime_us = 1234000;
    command_result = ESP_OK;
}

void mock_remote_maximum(void) {
    snapshot.config = (stage_config_t){60000, 999, 32, 5, 99, 7};
    snapshot.joint = snapshot.config;
    snapshot.mode = STAGE_ERROR;
    snapshot.preparing = snapshot.scanning = snapshot.cache_ready = true;
    snapshot.prep_done = snapshot.prep_total = 255;
    snapshot.scan_ch = 32;
    snapshot.scan_seconds = 65535;
    snapshot.scan_captures = UINT32_MAX;
    snapshot.sent = UINT16_MAX;
    snapshot.target_count = STAGE_TARGET_MAX;
    snapshot.result = ESP_ERR_INVALID_RESPONSE;
    worker_busy = hotshoe_armed = true;
    shot_us = UINT32_MAX;
    radio.fault = true;
    reset_reason = ESP_RST_PWR_GLITCH;
    uptime_us = INT64_MAX;
    memset(description.version, 'x', sizeof(description.version) - 1);
    description.version[sizeof(description.version) - 1] = '\0';
}

void mock_remote_task_error(int error) { snapshot.result = error; }
void mock_remote_command_result(int error) { command_result = error; }
void mock_remote_reset_reason(int reason) { reset_reason = (esp_reset_reason_t)reason; }
void mock_remote_uptime(int64_t value) { uptime_us = value; }
void mock_remote_fault(int fault) { radio.fault = fault != 0; }
unsigned mock_remote_arm_calls(void) { return arm_calls; }

const char *esp_err_to_name(esp_err_t error) {
    switch (error) {
    case ESP_OK: return "ESP_OK";
    case ESP_FAIL: return "ESP_FAIL";
    case ESP_ERR_INVALID_ARG: return "ESP_ERR_INVALID_ARG";
    case ESP_ERR_INVALID_STATE: return "ESP_ERR_INVALID_STATE";
    case ESP_ERR_TIMEOUT: return "ESP_ERR_TIMEOUT";
    case ESP_ERR_INVALID_RESPONSE: return "ESP_ERR_INVALID_RESPONSE";
    default: return "UNKNOWN ERROR";
    }
}

const esp_app_desc_t *esp_app_get_description(void) { return &description; }
esp_reset_reason_t esp_reset_reason(void) { return reset_reason; }
int64_t esp_timer_get_time(void) { return uptime_us; }
rf_state_t rf_transmitter_state(void) { return radio; }
void stage_app_snapshot(stage_ui_t *out, bool *busy) {
    if (out) *out = snapshot;
    if (busy) *busy = worker_busy;
}
void stage_app_armed_status(bool *armed, uint32_t *elapsed) {
    if (armed) *armed = hotshoe_armed;
    if (elapsed) *elapsed = shot_us;
}
esp_err_t stage_app_arm(void) { arm_calls++; return command_result; }
esp_err_t stage_app_shot(void) { return command_result; }
esp_err_t stage_app_bshot(void) { return command_result; }
esp_err_t stage_app_sync(void) { return command_result; }
esp_err_t stage_app_disarm(void) { return command_result; }
esp_err_t stage_app_prepare(void) { return command_result; }
esp_err_t stage_app_start_single(bool once) { return command_result; }
esp_err_t stage_app_start_joint(void) { return command_result; }
esp_err_t stage_app_legacy_fire(uint32_t gap) { return command_result; }
esp_err_t stage_app_probe(unsigned ch, unsigned id) { return command_result; }
esp_err_t stage_app_probe_range(unsigned ch, unsigned low, unsigned high) { return command_result; }
esp_err_t stage_app_scan_ex(unsigned ch, unsigned seconds, bool stop_on_hit) { return command_result; }
esp_err_t stage_app_clear_targets(void) { return command_result; }
esp_err_t stage_app_add_target(unsigned ch, unsigned id) { return command_result; }
esp_err_t stage_app_remove_target(unsigned index) { return command_result; }
void stage_app_stop(void) {}
esp_err_t stage_app_set(const stage_config_t *config) {
    if (command_result == ESP_OK) snapshot.config = *config;
    return command_result;
}
esp_err_t stage_app_set_joint(const stage_config_t *config) {
    if (command_result == ESP_OK) snapshot.joint = *config;
    return command_result;
}

char *remote_host_strtok_r(char *text, const char *delimiters, char **cursor) {
    char *start = text ? text : *cursor;
    start += strspn(start, delimiters);
    if (!*start) { *cursor = start; return NULL; }
    char *end = start + strcspn(start, delimiters);
    if (*end) *end++ = '\0';
    *cursor = end;
    return start;
}
