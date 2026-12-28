#ifndef PLUGPET_RESOURCE_FLASH_H
#define PLUGPET_RESOURCE_FLASH_H

#include "esp_err.h"

/* Mount the internal resource partition for the lifetime of the firmware. */
esp_err_t resource_flash_mount(const char *base_path);

#endif
