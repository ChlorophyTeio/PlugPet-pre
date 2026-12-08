@echo off
setlocal
REM PlugPet resource sync over UART (run from cmd.exe).
REM Selective: only files whose size+CRC changed since the last run are sent.
REM usage: DL_SD.bat [COMx] [-Full]
set "PORT=%~1"
if "%PORT%"=="" set "PORT=COM6"

if /I "%~2"=="-Full" (
    powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0DL_SD.ps1" -Port "%PORT%" -Full
) else (
    powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0DL_SD.ps1" -Port "%PORT%"
)
set "RC=%ERRORLEVEL%"
if not "%RC%"=="0" (
    echo.
    echo [DL_SD] FAILED ^(exit %RC%^). Check that %PORT% is free and the board is running.
    exit /b %RC%
)
echo [DL_SD] Resource sync completed.
exit /b 0
