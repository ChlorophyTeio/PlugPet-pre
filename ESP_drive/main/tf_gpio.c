#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "driver/uart.h"
#include "board_pins.h"

static const struct {
    gpio_num_t pin;
    const char *name;
    int contact;
} lines[] = {
    {SD_PIN_CLK, "CLK", 5}, {SD_PIN_CMD, "CMD", 3},
    {SD_PIN_D0, "DAT0", 7}, {SD_PIN_D1, "DAT1", 8},
    {SD_PIN_D2, "DAT2", 1}, {SD_PIN_D3, "DAT3", 2},
};
enum { COUNT = sizeof(lines) / sizeof(lines[0]) };

static void menu(void)
{
    puts("TF GPIO | EMPTY socket only! Power off before removing card.");
    puts("Confirm empty socket each time: EMPTY G = all, EMPTY 1..6 = single, S = stop, ? = help");
    for (int i = 0; i < COUNT; ++i)
        printf("%d: %s GPIO%d CARD1.%d\n", i+1, lines[i].name, lines[i].pin, lines[i].contact);
}

static bool check_levels(int low)
{
    bool ok = true;
    for (int i = 0; i < COUNT; ++i) {
        int actual = gpio_get_level(lines[i].pin);
        if (actual != (i != low)) {
            printf("TF mismatch: %s GPIO%d expected=%d actual=%d\n",
                   lines[i].name, lines[i].pin, i != low, actual);
            ok = false;
        }
    }
    return ok;
}

static bool hold(int low, int seconds)
{
    for (int i = 0; i < seconds * 10; ++i) {
        vTaskDelay(pdMS_TO_TICKS(100));
        uint8_t buf[128];
        int n = uart_read_bytes(UART_NUM_0, buf, sizeof(buf), 0);
        for (int j = 0; j < n; ++j) {
            if (buf[j] == 's' || buf[j] == 'S') {
                puts("TF stopped");
                return false;
            }
        }
        if (!check_levels(low)) return false;
    }
    return true;
}

static void scan(int first, int end)
{
    puts("TF baseline: all inputs, expect HIGH from external pull-ups");
    bool ok = hold(-1, 1);
    for (int i = first; ok && i < end; ++i) {
        gpio_num_t pin = lines[i].pin;
        printf("TF %d %s GPIO%d CARD1.%d LOW 5s\n", i+1, lines[i].name, pin, lines[i].contact);
        // Never drive high. Only sink current from the external pull-up.
        ESP_ERROR_CHECK(gpio_set_level(pin, 1));
        ESP_ERROR_CHECK(gpio_set_direction(pin, GPIO_MODE_INPUT_OUTPUT_OD));
        ESP_ERROR_CHECK(gpio_set_level(pin, 0));
        ok = hold(i, 5);
        ESP_ERROR_CHECK(gpio_set_direction(pin, GPIO_MODE_INPUT));
        printf("TF %s released, expect HIGH\n", lines[i].name);
        if (ok) ok = hold(-1, 2);
    }
    puts(ok ? "TF GPIO PASS (MCU only; verify socket with meter)" : "TF GPIO ABORTED, all inputs");
}

void app_main(void)
{
    gpio_config_t inputs = {.mode = GPIO_MODE_INPUT};
    for (int i = 0; i < COUNT; ++i) inputs.pin_bit_mask |= 1ULL << lines[i].pin;
    ESP_ERROR_CHECK(gpio_config(&inputs));
    ESP_ERROR_CHECK(uart_driver_install(UART_NUM_0, 1024, 0, 0, NULL, 0));
    menu();
    char command[7];
    size_t len = 0;
    for (;;) {
        uint8_t c;
        // Accept terminals that send a complete command without a newline.
        int n = uart_read_bytes(UART_NUM_0, &c, 1, len ? pdMS_TO_TICKS(1500) : portMAX_DELAY);
        if (n == 1 && c != '\r' && c != '\n') {
            if (len < sizeof(command)) command[len++] = c;
            else len = sizeof(command) + 1;
            continue;
        }
        if (len == sizeof(command) && memcmp(command, "EMPTY ", 6) == 0) {
            int key = command[6];
            if (key == 'G') scan(0, COUNT);
            else if (key >= '1' && key < '1' + COUNT) scan(key - '1', key - '0');
            else menu();
        } else if (len) {
            menu();
        }
        len = 0;
    }
}
