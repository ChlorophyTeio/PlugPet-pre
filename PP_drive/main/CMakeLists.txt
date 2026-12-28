if(PLUGPET_TF_GPIO)
    idf_component_register(SRCS "tf_gpio.c" INCLUDE_DIRS "."
                           REQUIRES driver esp_driver_gpio esp_driver_uart)
    return()
endif()

if(PLUGPET_TF_DIAG)
    idf_component_register(SRCS "tf_diag.c" INCLUDE_DIRS "."
                           REQUIRES driver sdmmc esp_driver_sdmmc esp_driver_sdspi esp_driver_spi esp_driver_gpio)
    return()
endif()

idf_component_register(SRCS "main.c" "network.c" "resource_flash.c" "ram_preview.c"
                       INCLUDE_DIRS "."
                       REQUIRES driver
                                esp_timer
                                esp_lcd
                                fatfs
                                sdmmc
                                esp_driver_sdmmc
                                esp_driver_spi
                                esp_driver_gpio
                                esp_driver_uart
                       PRIV_REQUIRES protocomm esp_wifi esp_netif esp_event nvs_flash esp_http_server app_update mbedtls esp_partition wear_levelling)
