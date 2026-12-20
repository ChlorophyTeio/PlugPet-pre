#pragma once
#include <stdbool.h>
void network_start(void);
void network_command(const char *line);
bool network_time_valid(void);
void network_health(bool healthy);
