# ESP32-S3 desk pet —— SD 配置驱动的 UI/动画系统
cmake_minimum_required(VERSION 3.16)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)

# Keep native ESP-IDF's tracked lockfile separate from PlatformIO's SDK version.
if(PLUGPET_PLATFORMIO)
    idf_build_set_property(DEPENDENCIES_LOCK "${CMAKE_BINARY_DIR}/dependencies.lock")
endif()

if(NOT PLUGPET_TF_DIAG AND NOT PLUGPET_TF_GPIO)
    set(version_file "${CMAKE_CURRENT_SOURCE_DIR}/../VERSION")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${version_file}")
    file(READ "${version_file}" release_id)
    string(STRIP "${release_id}" release_id)
    if(NOT release_id MATCHES "^[0-9][0-9](0[1-9]|1[0-2])(0[1-9]|[1-9][0-9])$")
        message(FATAL_ERROR "Expected YYMMNN in VERSION")
    endif()
    # Existing OTA and USB loaders require this family prefix.
    set(PROJECT_VER "ppnet-${release_id}")
endif()
project(esp_desk_sys)
