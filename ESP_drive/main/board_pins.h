#ifndef PLUGPET_BOARD_PINS_H
#define PLUGPET_BOARD_PINS_H

#include "driver/touch_pad.h"
#include "sdkconfig.h"

#if CONFIG_IDF_TARGET_ESP32
/* ESP32-WROOM-32 with an external ST7789 connected using jumpers. */
#define LCD_PIN_SCLK 18
#define LCD_PIN_MOSI 23
#define LCD_PIN_CS   21
#define LCD_PIN_DC   22
#define LCD_PIN_RST  25
#define LCD_PIN_BL   26
#define LCD_PIXEL_CLOCK_HZ 20000000
#define LCD_DRAW_LINES 20

#define TOUCH_PAD_LEFT   TOUCH_PAD_NUM7
#define TOUCH_PAD_MIDDLE TOUCH_PAD_NUM8
#define TOUCH_PAD_RIGHT  TOUCH_PAD_NUM9
#define TOUCH_GPIO_LEFT   27
#define TOUCH_GPIO_MIDDLE 33
#define TOUCH_GPIO_RIGHT  32

#define BOARD_HAS_SDMMC 0
#else
/* ESP32-S3 N16R8. */
#define LCD_PIN_SCLK 12
#define LCD_PIN_MOSI 11
#define LCD_PIN_CS   10
#define LCD_PIN_DC    9
#define LCD_PIN_RST   8
#define LCD_PIN_BL    3
#define LCD_PIXEL_CLOCK_HZ 80000000
#define LCD_DRAW_LINES 240

/* microSD, SDMMC 4-bit */
#define BOARD_HAS_SDMMC 1
#define SD_PIN_CLK 15
#define SD_PIN_CMD 16
#define SD_PIN_D0  17
#define SD_PIN_D1  18
#define SD_PIN_D2  21
#define SD_PIN_D3  14

#define TOUCH_PAD_LEFT   TOUCH_PAD_NUM4
#define TOUCH_PAD_MIDDLE TOUCH_PAD_NUM5
#define TOUCH_PAD_RIGHT  TOUCH_PAD_NUM6
#define TOUCH_GPIO_LEFT   4
#define TOUCH_GPIO_MIDDLE 5
#define TOUCH_GPIO_RIGHT  6
#endif

#endif
