/* Win32 TinyCC provides strcasecmp in string.h, but no POSIX strtok_r. */
#pragma once
#include <string.h>
char *remote_host_strtok_r(char *text, const char *delimiters, char **cursor);
#define strtok_r remote_host_strtok_r
