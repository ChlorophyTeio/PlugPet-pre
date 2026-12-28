#pragma once
#include <stdbool.h>
void network_load_settings(void);
void network_start(void);
void network_command(const char *line);
bool network_time_valid(void);
int network_wifi_rssi(void);
void network_health(bool healthy);

#include <stddef.h>
void network_output(const char *data, size_t len);
bool network_read(char *line); // buffer >= 512 bytes
int network_printf(const char *fmt, ...) __attribute__((format(printf,1,2)));
void network_files(size_t (*process)(char *,size_t,char *,size_t));

#include <stdint.h>
void network_cast_wait(unsigned ms);
unsigned network_cast_skipped(void);
bool network_cast(void (*draw)(const uint16_t *));

int network_rotation(void);
int network_mirror(void);
void network_default_mirror(int mask);

int network_brightness(void);

void network_gesture(bool revoke);
void network_notice(char *out,size_t capacity);
