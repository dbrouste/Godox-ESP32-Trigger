/* Host and original linenoise stand-ins; the wrapper is production C. */
#include "driver/usb_serial_jtag.h"
#include "freertos/task.h"
#include <stddef.h>
#include <string.h>

static unsigned char connections[64];
static size_t connection_count, connection_index;
static unsigned connection_checks, real_calls, unsafe_calls;
static bool last_connected, null_line;
static TickType_t delays[64];
static unsigned delay_count;
static const char *last_prompt;
static char returned_line[] = "status";

void mock_usb_console_reset(void) {
    memset(connections, 1, sizeof(connections));
    connection_count = 1;
    connection_index = 0;
    connection_checks = real_calls = unsafe_calls = delay_count = 0;
    last_connected = true;
    null_line = false;
    last_prompt = NULL;
}

void mock_usb_console_connections(const unsigned char *steps, size_t count) {
    if (count > sizeof(connections)) count = sizeof(connections);
    memcpy(connections, steps, count);
    connection_count = count;
    connection_index = 0;
}
void mock_usb_console_null_line(int enabled) { null_line = enabled != 0; }
unsigned mock_usb_console_real_calls(void) { return real_calls; }
unsigned mock_usb_console_unsafe_calls(void) { return unsafe_calls; }
unsigned mock_usb_console_connection_checks(void) { return connection_checks; }
unsigned mock_usb_console_delay_count(void) { return delay_count; }
TickType_t mock_usb_console_delay(unsigned index) { return delays[index]; }
const char *mock_usb_console_prompt(void) { return last_prompt; }
char *mock_usb_console_line(void) { return returned_line; }

bool usb_serial_jtag_is_connected(void) {
    connection_checks++;
    if (connection_index < connection_count)
        last_connected = connections[connection_index++] != 0;
    return last_connected;
}

void vTaskDelay(TickType_t ticks) {
    if (delay_count < sizeof(delays) / sizeof(delays[0]))
        delays[delay_count++] = ticks;
}

char *__real_linenoise(const char *prompt) {
    real_calls++;
    if (!last_connected) unsafe_calls++;
    last_prompt = prompt;
    return null_line ? NULL : returned_line;
}
