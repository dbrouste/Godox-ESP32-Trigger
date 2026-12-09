/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "driver/usb_serial_jtag.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "linenoise/linenoise.h"

/* --wrap=linenoise intercepts the SDK REPL without changing the SDK. Wrapping
 * the whole call also covers failures writing a prompt before the first read. */
extern char *__real_linenoise(const char *prompt);

char *__wrap_linenoise(const char *prompt) {
    /* IDF 5.5 returns immediately when USB has no host. Its REPL retries NULL
     * lines without yielding, starving IDLE and triggering the task watchdog
     * on battery/charger power. Keep the console asleep until a host appears. */
    while (!usb_serial_jtag_is_connected())
        vTaskDelay(pdMS_TO_TICKS(100));

    char *line = __real_linenoise(prompt);
    /* Also yield if the cable disappears during terminal output or input. */
    if (!line)
        vTaskDelay(pdMS_TO_TICKS(10));
    return line;
}
