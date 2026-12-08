@echo off
rem Build for ESP32-S3.
setlocal
where idf.py >nul 2>&1
if errorlevel 1 (
    echo Open an ESP-IDF Command Prompt or run the ESP-IDF export.bat first.
    exit /b 1
)
pushd "%~dp0" || exit /b 1
if not exist sdkconfig (
    idf.py set-target esp32s3
    if errorlevel 1 (
        popd
        exit /b 1
    )
)
idf.py build
set "RESULT=%errorlevel%"
popd
exit /b %RESULT%
