/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include "esp_err.h"
#include <stddef.h>

esp_err_t remote_ctrl_init(void);
esp_err_t remote_ctrl_exec(const char *line, char *reply, size_t reply_cap);
int remote_ctrl_status_json(char *buf, size_t cap);
int remote_ctrl_targets_json(char *buf, size_t cap);
const char *remote_ctrl_reset_reason(void);
