@echo off
REM ESP32-S3 desk-pet hardware self-test: build (run from cmd.exe)
set MSYSTEM=
set MSYS=
set IDF_PATH=D:\TOOLS\ESP-IDF\.espressif\v5.4.4\esp-idf
set IDF_TOOLS_PATH=C:\Espressif
set IDF_PYTHON_ENV_PATH=C:\Espressif\tools\python\v5.4.4\venv
set IDF_CCACHE_ENABLE=1
call D:\TOOLS\ESP-IDF\.espressif\v5.4.4\esp-idf\export.bat
if errorlevel 1 exit /b %errorlevel%

cd /d "%~dp0"

REM First build: create sdkconfig and select target esp32s3
if not exist sdkconfig (
    idf.py set-target esp32s3
    if errorlevel 1 exit /b %errorlevel%
)

idf.py build
