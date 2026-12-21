# ESP32-S3 desk pet —— SD 配置驱动的 UI/动画系统
cmake_minimum_required(VERSION 3.16)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)

# Keep native ESP-IDF's tracked lockfile separate from PlatformIO's SDK version.
if(PLUGPET_PLATFORMIO)
    idf_build_set_property(DEPENDENCIES_LOCK "${CMAKE_BINARY_DIR}/dependencies.lock")
endif()

if(NOT PLUGPET_TF_DIAG AND NOT PLUGPET_TF_GPIO)
    set(PROJECT_VER "ppnet-2.0")
endif()
project(esp_desk_sys)
