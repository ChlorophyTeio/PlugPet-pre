#ifndef PLUGPET_RAM_PREVIEW_H
#define PLUGPET_RAM_PREVIEW_H
#include <stdbool.h>
bool ram_preview_busy(void);
void ram_preview_command(const char *line);
void ram_preview_tick(void);
void ram_preview_clear(void);
#endif
