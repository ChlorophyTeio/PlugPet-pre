#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "driver/sdmmc_host.h"
#include "driver/sdspi_host.h"
#include "driver/spi_master.h"
#include "sdmmc_cmd.h"
#include "board_pins.h"

static const int pins[] = {SD_PIN_CLK, SD_PIN_CMD, SD_PIN_D0, SD_PIN_D1, SD_PIN_D2, SD_PIN_D3};
static const char *const labels[] = {"CLK", "CMD", "D0", "D1", "D2", "D3"};
static sdmmc_card_t card;
static DMA_ATTR uint8_t sector[512];

static void sample_inputs(void)
{
    gpio_config_t input = {.mode = GPIO_MODE_INPUT};
    for (int i = 0; i < 6; ++i) input.pin_bit_mask |= 1ULL << pins[i];
    ESP_ERROR_CHECK(gpio_config(&input));
    vTaskDelay(pdMS_TO_TICKS(20));
    printf("TF inputs (external pulls only):");
    for (int i = 0; i < 6; ++i)
        printf(" %s/GPIO%d=%d", labels[i], pins[i], gpio_get_level(pins[i]));
    puts("");
}

// Record command results without blocking the initialization sequence on UART.
static esp_err_t (*transact)(int, sdmmc_command_t *);
static struct {
    unsigned opcode;
    esp_err_t result;
    unsigned repeats;
} trace[48];
static size_t used;
static bool truncated;

static esp_err_t record(int slot, sdmmc_command_t *cmd)
{
    esp_err_t err = transact(slot, cmd);
    esp_err_t result = err == ESP_OK ? cmd->error : err;
    if (used && trace[used-1].opcode == cmd->opcode && trace[used-1].result == result) {
        ++trace[used-1].repeats;
    } else if (used < sizeof(trace) / sizeof(trace[0])) {
        trace[used].opcode = cmd->opcode;
        trace[used].result = result;
        trace[used++].repeats = 1;
    } else {
        truncated = true;
    }
    return err;
}

static bool probe(sdmmc_host_t host)
{
    used = 0;
    truncated = false;
    transact = host.do_transaction;
    host.do_transaction = record;
    esp_err_t err = sdmmc_card_init(&host, &card);
    for (size_t i = 0; i < used; ++i)
        printf("  CMD%u x%u %s\n", trace[i].opcode, trace[i].repeats, esp_err_to_name(trace[i].result));
    if (truncated) puts("  ... trace truncated");
    printf("TF init=%s\n", esp_err_to_name(err));
    if (err != ESP_OK) return false;
    sdmmc_card_print_info(stdout, &card);
    if (card.csd.sector_size != sizeof(sector)) {
        puts("TF unexpected sector size, skipping read");
        return false;
    }
    err = sdmmc_read_sectors(&card, sector, 0, 1);
    printf("TF read LBA0=%s\n", esp_err_to_name(err));
    return err == ESP_OK;
}

static bool native_test(int width, int khz)
{
    printf("TF SDMMC %d-bit max=%d kHz\n", width, khz);
    sdmmc_host_t host = SDMMC_HOST_DEFAULT();
    host.slot = SDMMC_HOST_SLOT_1;
    host.max_freq_khz = khz;
    sdmmc_slot_config_t slot = SDMMC_SLOT_CONFIG_DEFAULT();
    slot.width = width;
    slot.clk = SD_PIN_CLK;
    slot.cmd = SD_PIN_CMD;
    slot.d0 = SD_PIN_D0;
    slot.d1 = SD_PIN_D1;
    slot.d2 = SD_PIN_D2;
    slot.d3 = SD_PIN_D3;
    esp_err_t err = host.init();
    if (err != ESP_OK) {
        printf("TF host=%s\n", esp_err_to_name(err));
        return false;
    }
    err = sdmmc_host_init_slot(host.slot, &slot);
    if (err != ESP_OK) printf("TF slot=%s\n", esp_err_to_name(err));
    bool ok = err == ESP_OK && probe(host);
    ESP_ERROR_CHECK(sdmmc_host_deinit());
    return ok;
}

static bool spi_test(void)
{
    puts("TF SPI max=400 kHz CS=GPIO14");
    sdmmc_host_t host = SDSPI_HOST_DEFAULT();
    host.max_freq_khz = 400;
    spi_bus_config_t bus = {
        .mosi_io_num = SD_PIN_CMD, .miso_io_num = SD_PIN_D0, .sclk_io_num = SD_PIN_CLK,
        .quadwp_io_num = -1, .quadhd_io_num = -1,
    };
    sdspi_device_config_t dev = SDSPI_DEVICE_CONFIG_DEFAULT();
    dev.host_id = host.slot;
    dev.gpio_cs = SD_PIN_D3;
    esp_err_t err = spi_bus_initialize(dev.host_id, &bus, SPI_DMA_CH_AUTO);
    if (err != ESP_OK) {
        printf("TF SPI bus=%s\n", esp_err_to_name(err));
        return false;
    }
    err = host.init();
    bool ok = false;
    if (err == ESP_OK) {
        sdspi_dev_handle_t handle;
        err = sdspi_host_init_device(&dev, &handle);
        if (err == ESP_OK) {
            host.slot = handle;
            ok = probe(host);
            sdspi_host_remove_device(handle);
        }
        sdspi_host_deinit();
    }
    if (err != ESP_OK) printf("TF SPI setup=%s\n", esp_err_to_name(err));
    spi_bus_free(dev.host_id);
    return ok;
}

void app_main(void)
{
    puts("=== PlugPet TF DIAG: read only, no filesystem ===");
    vTaskDelay(pdMS_TO_TICKS(1000));
    sample_inputs();
    bool slow = native_test(1, 400);
    sample_inputs();
    bool wide = native_test(4, 20000);
    const char *spi = "SKIP";
    if (!wide) {
        sample_inputs();
        spi = spi_test() ? "PASS" : "FAIL";
    }
    printf("TF RESULT 1bit=%s 4bit=%s SPI=%s\n", slow ? "PASS" : "FAIL", wide ? "PASS" : "FAIL", spi);
    puts("Power off fully before testing again, especially after SPI.");
}
