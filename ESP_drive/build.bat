@echo off
setlocal EnableExtensions DisableDelayedExpansion
if /I "%~1"=="/?" goto usage
if /I "%~1"=="--help" goto usage
if not "%~1"=="" (
    >&2 echo [FAIL] This script takes no arguments.
    call :usage
    exit /b 2
)
if exist "%~dp0sdkconfig" goto build
echo [build] No sdkconfig. Initializing ESP32-S3 defaults.
call "%~dp0idf-run.bat" set-target esp32s3
if not "%ERRORLEVEL%"=="0" exit /b %ERRORLEVEL%

:build
call "%~dp0idf-run.bat" build
exit /b %ERRORLEVEL%

:usage
echo Usage: %~nx0
echo Builds the existing sdkconfig. A fresh native build defaults to ESP32-S3.
exit /b 0
