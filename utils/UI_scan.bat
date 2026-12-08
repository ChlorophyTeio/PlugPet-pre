@echo off
setlocal
REM ESP_desk UI scan over UART (runtime tool, run from cmd.exe)
REM Flow: cn:esp bind -> every 2s: su:i -> ul:n,ui,i -> cn:ram (print PSRAM)
REM usage: UI_scan.bat [COMx] [start] [end]
set "PORT=%~1"
if "%PORT%"=="" set "PORT=COM6"
set "ARGS="
if not "%~2"=="" set "ARGS=%ARGS% -Start %~2"
if not "%~3"=="" set "ARGS=%ARGS% -End %~3"

powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0UI_scan.ps1" -Port "%PORT%" %ARGS%
set "RC=%ERRORLEVEL%"
if not "%RC%"=="0" (
    echo.
    echo [UI_scan] FAILED ^(exit %RC%^). Check that %PORT% is free and the board is running.
    exit /b %RC%
)
exit /b 0
