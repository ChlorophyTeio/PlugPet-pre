#ifndef PCASSIST_RESOURCE_SYNC_H
#define PCASSIST_RESOURCE_SYNC_H

#include <stdbool.h>
#include <stddef.h>
#include <wchar.h>

bool resource_sync_start(const wchar_t *source, const wchar_t *port,
                         char *error, size_t cap);
bool resource_sync_active(void);
/* 0 while running, 1 on success, -1 on failure. Call while active. */
int resource_sync_poll(void (*on_line)(const char *));

#endif
