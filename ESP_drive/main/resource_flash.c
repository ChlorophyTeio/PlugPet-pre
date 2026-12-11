#include <stdbool.h>
#include <stdint.h>

#include "esp_partition.h"
#include "esp_vfs_fat.h"
#include "wear_levelling.h"

#include "resource_flash.h"

#define RESOURCE_PARTITION "petdata"

static wl_handle_t resource_handle = WL_INVALID_HANDLE;

/* Only format an entirely erased partition. A mount failure on an existing
 * filesystem must not erase resources that could still be recovered. */
static esp_err_t is_partition_erased(const esp_partition_t *partition, bool *erased)
{
    uint32_t words[256];
    *erased = false;

    for (size_t offset = 0; offset < partition->size;) {
        size_t bytes = partition->size - offset;
        if (bytes > sizeof(words)) {
            bytes = sizeof(words);
        }
        esp_err_t err = esp_partition_read(partition, offset, words, bytes);
        if (err != ESP_OK) {
            return err;
        }
        const uint8_t *data = (const uint8_t *)words;
        for (size_t i = 0; i < bytes; ++i) {
            if (data[i] != UINT8_MAX) {
                return ESP_OK;
            }
        }
        offset += bytes;
    }
    *erased = true;
    return ESP_OK;
}

esp_err_t resource_flash_mount(const char *base_path)
{
    if (resource_handle != WL_INVALID_HANDLE) {
        return ESP_OK;
    }
    const esp_partition_t *partition = esp_partition_find_first(
        ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_FAT, RESOURCE_PARTITION);
    if (partition == NULL) {
        return ESP_ERR_NOT_FOUND;
    }

    esp_vfs_fat_mount_config_t config = {
        .max_files = 8,
        .allocation_unit_size = 4096,
    };
    esp_err_t err = is_partition_erased(partition, &config.format_if_mount_failed);
    if (err != ESP_OK) {
        return err;
    }

    wl_handle_t handle = WL_INVALID_HANDLE;
    err = esp_vfs_fat_spiflash_mount_rw_wl(base_path, RESOURCE_PARTITION, &config, &handle);
    if (err == ESP_OK) {
        resource_handle = handle;
    } else if (handle != WL_INVALID_HANDLE) {
        /* FAT registration can fail after WL has already allocated a handle. */
        wl_unmount(handle);
    }
    return err;
}
