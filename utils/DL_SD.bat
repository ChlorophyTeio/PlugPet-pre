@echo off
setlocal
REM ESP_desk SD card hot update over UART (runtime tool, run from cmd.exe)
REM Selective: only files whose size+CRC changed since the last run are sent.
REM usage: DL_SD.bat [COMx]
set "PORT=%~1"
if "%PORT%"=="" set "PORT=COM6"

powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0DL_SD.ps1" -Port "%PORT%"
set "RC=%ERRORLEVEL%"
if not "%RC%"=="0" (
    echo.
    echo [DL_SD] FAILED ^(exit %RC%^). Check that %PORT% is free and the board is running.
    exit /b %RC%
)
echo [DL_SD] SD hot update completed.
exit /b 0
