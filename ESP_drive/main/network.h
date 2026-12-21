#pragma once
#include <stdbool.h>
void network_start(void);
void network_command(const char *line);
bool network_time_valid(void);
void network_health(bool healthy);

#include <stddef.h>
void network_output(const char *data, size_t len);
bool network_read(char *line); // buffer >= 512 bytes
int network_printf(const char *fmt, ...) __attribute__((format(printf,1,2)));
