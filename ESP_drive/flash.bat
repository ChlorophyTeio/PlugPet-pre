@echo off
REM ESP32-S3 desk-pet hardware self-test: flash
REM usage: flash.bat [COM port]   default COM6 (on-board CH343)
set MSYSTEM=
set MSYS=
set IDF_PATH=D:\TOOLS\ESP-IDF\.espressif\v5.4.4\esp-idf
set IDF_TOOLS_PATH=C:\Espressif
set IDF_PYTHON_ENV_PATH=C:\Espressif\tools\python\v5.4.4\venv
call D:\TOOLS\ESP-IDF\.espressif\v5.4.4\esp-idf\export.bat
if errorlevel 1 exit /b %errorlevel%

cd /d "%~dp0"

set PORT=%~1
if "%PORT%"=="" set PORT=COM6

idf.py -p %PORT% -b 460800 flash
