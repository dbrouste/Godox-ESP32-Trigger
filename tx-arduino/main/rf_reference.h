#pragma once
#include "esp_err.h"
#include <stdbool.h>
#ifdef __cplusplus
extern "C" {
#endif
/* No IQ backend calls, SRAM allocation or direct register access. */
esp_err_t rf_reference_start(bool cw, unsigned channel);
esp_err_t rf_reference_pulse(void);
esp_err_t rf_reference_stop(void);
#ifdef __cplusplus
}
#endif
