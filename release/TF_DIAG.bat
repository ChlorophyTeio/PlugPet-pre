@echo off
setlocal EnableExtensions DisableDelayedExpansion
set "PORT=%~1"
set "IMAGE=tf_diag.bin"
if /I "%~2"=="gpio" set "IMAGE=tf_gpio.bin"
if not defined PORT set /p "PORT=ESP32-S3 port (e.g. COM4): "
if not defined PORT (
    echo [FAIL] Enter a COM port.
    pause
    exit /b 1
)
set "FW=%~dp0ESP_Firmware"
set "PYTHONPATH=%FW%\tools"
set "PYTHONDONTWRITEBYTECODE=1"
if exist "%FW%\python\python.exe" (
    set PY="%FW%\python\python.exe"
    goto check_py
)
set "PY=py -3"
py -3 -c "import esptool,serial" >nul 2>&1
if errorlevel 1 (
    where python.exe 2>nul | findstr /i /v /l "WindowsApps" >nul
    if errorlevel 1 (
        echo [FAIL] Install Python 3 from https://www.python.org/downloads/
        pause
        exit /b 1
    )
    set "PY=python"
)
:check_py
%PY% -c "import esptool,serial" >nul 2>&1
if errorlevel 1 (
    echo Python 3 and the release ESP_Firmware tools are required.
    pause
    exit /b 1
)
echo PlugPet S3 N16R8 only. Replaces app with serial-only TF diagnostics.
echo Restore normal operation using DL_FW.bat after testing.
echo Flashing %IMAGE%
%PY% -m esptool --chip esp32s3 -p "%PORT%" -b 460800 write_flash 0x10000 "%FW%\%IMAGE%"
if errorlevel 1 (
    echo Flash failed. Enter download mode with BOOT and RESET, then retry.
    pause
    exit /b 1
)
if "%IMAGE%"=="tf_gpio.bin" (
    echo Keep TF socket EMPTY. Serial 115200. Send EMPTY G or EMPTY 1 through EMPTY 6.
    echo Send S to stop. Do not insert a card during this test.
    pause
    exit /b 0
)
echo Disconnect power, insert TF, reconnect with a 115200 serial terminal.
echo Copy the log through TF RESULT. Power off fully after SPI tests.
pause
