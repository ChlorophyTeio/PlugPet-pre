cmake_minimum_required(VERSION 3.20)

project(PC_Assistant LANGUAGES C CXX VERSION 0.1.0)

# ---------------------------------------------------------------------------
# 全局编译配置
# ---------------------------------------------------------------------------
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS ON)
set(CMAKE_CXX_STANDARD 11)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS ON)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_SOURCE_DIR}/release)
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)

add_compile_definitions(_CRT_SECURE_NO_WARNINGS)
if(WIN32)
    add_compile_definitions(UNICODE _UNICODE)
endif()

set(PCASSIST_C_WARNINGS
    -Wall
    -Wextra
    -Wno-unused-parameter
    -Wno-unused-function
    -Wno-unused-variable
    -Wno-missing-field-initializers
    -Wno-sign-compare
    -Wno-error=incompatible-pointer-types
    -Wno-error=int-conversion
    -Wno-error=implicit-function-declaration
    -Wno-error=implicit-int
    "-D__FUNCTIONW__=L\"(lcui)\""
)
add_compile_options("$<$<COMPILE_LANGUAGE:C,CXX>:${PCASSIST_C_WARNINGS}>")

# ---------------------------------------------------------------------------
# LCUI 头文件目录
# ---------------------------------------------------------------------------
set(PCASSIST_ROOT ${CMAKE_CURRENT_SOURCE_DIR})
set(LCUI_INCLUDE_DIRS
    ${PCASSIST_ROOT}/include
    ${PCASSIST_ROOT}/lib/yutil/include
    ${PCASSIST_ROOT}/lib/thread/include
    ${PCASSIST_ROOT}/lib/css/include
    ${PCASSIST_ROOT}/lib/pandagl/include
    ${PCASSIST_ROOT}/lib/ptk/include
    ${PCASSIST_ROOT}/lib/worker/include
    ${PCASSIST_ROOT}/lib/router/include
    ${PCASSIST_ROOT}/lib/ui/include
    ${PCASSIST_ROOT}/lib/ui-cursor/include
    ${PCASSIST_ROOT}/lib/ui-server/include
    ${PCASSIST_ROOT}/lib/ui-router/include
    ${PCASSIST_ROOT}/lib/ui-xml/include
)

add_library(lcui_headers INTERFACE)
target_include_directories(lcui_headers INTERFACE ${LCUI_INCLUDE_DIRS})

function(pcassist_add_module name)
    add_library(${name} STATIC ${ARGN})
    target_link_libraries(${name} PUBLIC lcui_headers)
endfunction()

# ---------------------------------------------------------------------------
# LCUI 子模块
# ---------------------------------------------------------------------------
file(GLOB YUTIL_SOURCES CONFIGURE_DEPENDS ${PCASSIST_ROOT}/lib/yutil/src/*.c)
file(GLOB THREAD_SOURCES CONFIGURE_DEPENDS ${PCASSIST_ROOT}/lib/thread/src/*.c)
file(GLOB CSS_SOURCES CONFIGURE_DEPENDS ${PCASSIST_ROOT}/lib/css/src/*.c
    ${PCASSIST_ROOT}/lib/css/src/**/*.c)
file(GLOB PANDAGL_SOURCES CONFIGURE_DEPENDS ${PCASSIST_ROOT}/lib/pandagl/src/*.c
    ${PCASSIST_ROOT}/lib/pandagl/src/**/*.c)
file(GLOB PTK_SOURCES CONFIGURE_DEPENDS ${PCASSIST_ROOT}/lib/ptk/src/*.c)
file(GLOB PTK_WIN32_SOURCES CONFIGURE_DEPENDS ${PCASSIST_ROOT}/lib/ptk/src/windows/*.c)
file(GLOB WORKER_SOURCES CONFIGURE_DEPENDS ${PCASSIST_ROOT}/lib/worker/src/*.c)
file(GLOB ROUTER_SOURCES CONFIGURE_DEPENDS ${PCASSIST_ROOT}/lib/router/src/*.c)
file(GLOB UI_SOURCES CONFIGURE_DEPENDS ${PCASSIST_ROOT}/lib/ui/src/*.c
    ${PCASSIST_ROOT}/lib/ui/src/**/*.c)
file(GLOB UI_CURSOR_SOURCES CONFIGURE_DEPENDS ${PCASSIST_ROOT}/lib/ui-cursor/src/*.c
    ${PCASSIST_ROOT}/lib/ui-cursor/src/**/*.c)
file(GLOB UI_SERVER_SOURCES CONFIGURE_DEPENDS ${PCASSIST_ROOT}/lib/ui-server/src/*.c
    ${PCASSIST_ROOT}/lib/ui-server/src/**/*.c)
file(GLOB UI_ROUTER_SOURCES CONFIGURE_DEPENDS ${PCASSIST_ROOT}/lib/ui-router/src/*.c
    ${PCASSIST_ROOT}/lib/ui-router/src/**/*.c)
file(GLOB UI_XML_SOURCES CONFIGURE_DEPENDS ${PCASSIST_ROOT}/lib/ui-xml/src/*.c
    ${PCASSIST_ROOT}/lib/ui-xml/src/**/*.c)
file(GLOB LCUI_SOURCES CONFIGURE_DEPENDS ${PCASSIST_ROOT}/src/*.c
    ${PCASSIST_ROOT}/src/**/*.c)

pcassist_add_module(yutil ${YUTIL_SOURCES})
pcassist_add_module(libthread ${THREAD_SOURCES})
target_link_libraries(libthread PUBLIC yutil)

pcassist_add_module(libcss ${CSS_SOURCES})
target_link_libraries(libcss PUBLIC yutil)

# 第三方静态库：freetype（字体渲染）
add_library(freetype STATIC IMPORTED)
set_target_properties(freetype PROPERTIES
    IMPORTED_LOCATION ${PCASSIST_ROOT}/third_party/freetype/lib/libfreetype.a
    INTERFACE_INCLUDE_DIRECTORIES ${PCASSIST_ROOT}/third_party/freetype/include/freetype2
)

# 第三方静态库：expat（供后续 xlsx 等解析功能复用）
add_library(expat STATIC IMPORTED)
set_target_properties(expat PROPERTIES
    IMPORTED_LOCATION ${PCASSIST_ROOT}/third_party/expat/lib/libexpat.a
    INTERFACE_INCLUDE_DIRECTORIES ${PCASSIST_ROOT}/third_party/expat/include
    INTERFACE_COMPILE_DEFINITIONS XML_STATIC
)

# 第三方源码：miniz（供后续压缩包/表格解析复用）
add_library(miniz STATIC ${PCASSIST_ROOT}/third_party/miniz/miniz.c)
target_include_directories(miniz PUBLIC ${PCASSIST_ROOT}/third_party/miniz)
target_compile_options(miniz PRIVATE -w)

pcassist_add_module(pandagl ${PANDAGL_SOURCES})
target_link_libraries(pandagl PUBLIC yutil)
target_link_libraries(pandagl PRIVATE freetype)

pcassist_add_module(libptk ${PTK_SOURCES} ${PTK_WIN32_SOURCES})
target_link_libraries(libptk PUBLIC yutil pandagl)
if(WIN32)
    target_link_libraries(libptk PUBLIC user32 gdi32 shell32 imm32)
endif()

pcassist_add_module(libworker ${WORKER_SOURCES})
target_link_libraries(libworker PUBLIC yutil libthread)

pcassist_add_module(libui ${UI_SOURCES})
target_link_libraries(libui PUBLIC yutil pandagl libcss)

pcassist_add_module(libui-cursor ${UI_CURSOR_SOURCES})
target_link_libraries(libui-cursor PUBLIC yutil pandagl libptk)

pcassist_add_module(libui-server ${UI_SERVER_SOURCES})
target_link_libraries(libui-server PUBLIC yutil pandagl libptk libui libui-cursor)

pcassist_add_module(librouter ${ROUTER_SOURCES})
target_link_libraries(librouter PUBLIC yutil libui)

pcassist_add_module(libui-router ${UI_ROUTER_SOURCES})
target_link_libraries(libui-router PUBLIC yutil libui librouter)

pcassist_add_module(libui-xml ${UI_XML_SOURCES})
target_link_libraries(libui-xml PUBLIC yutil libui libcss pandagl)

pcassist_add_module(lcui ${LCUI_SOURCES})
target_link_libraries(lcui PUBLIC
    yutil
    libthread
    libptk
    libworker
    pandagl
    libcss
    libui
    libui-cursor
    libui-server
    librouter
    libui-router
    libui-xml
)

# ---------------------------------------------------------------------------
# 应用
# ---------------------------------------------------------------------------
file(GLOB APP_SOURCES CONFIGURE_DEPENDS ${PCASSIST_ROOT}/app/*.c
    ${PCASSIST_ROOT}/app/*.cpp)

add_executable(PC_Assistant ${APP_SOURCES})
if(WIN32)
    enable_language(RC)
    target_sources(PC_Assistant PRIVATE ${PCASSIST_ROOT}/app/plugpet.rc)
    set_source_files_properties(${PCASSIST_ROOT}/app/plugpet.rc PROPERTIES
        OBJECT_DEPENDS "${PCASSIST_ROOT}/app/plugpet.ico;${PCASSIST_ROOT}/app/resource.h;${PCASSIST_ROOT}/../utils/DL_SD.ps1")
    target_include_directories(PC_Assistant PRIVATE
        "$<$<COMPILE_LANGUAGE:RC>:${PCASSIST_ROOT}/app>"
        "$<$<COMPILE_LANGUAGE:RC>:${PCASSIST_ROOT}/../utils>")
endif()
target_include_directories(PC_Assistant PRIVATE
    ${PCASSIST_ROOT}/../PC_Patch/include)
target_link_libraries(PC_Assistant PRIVATE lcui comdlg32 gdiplus shell32 windowscodecs ole32 miniz)

set_target_properties(PC_Assistant PROPERTIES
    WIN32_EXECUTABLE TRUE
    ADDITIONAL_CLEAN_FILES "${CMAKE_SOURCE_DIR}/release/PC_Assistant.exe"
)
