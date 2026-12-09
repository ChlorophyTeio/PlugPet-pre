#ifndef PCASSIST_CONFIG_IO_H
#define PCASSIST_CONFIG_IO_H

#include <stdbool.h>
#include <stdio.h>
#include <windows.h>

/* The temporary file stays on the same volume as the destination. */
FILE *config_open_temp(const wchar_t *path, wchar_t temp[MAX_PATH]);
bool config_replace(FILE *file, const wchar_t *temp, const wchar_t *path);

#endif
