@echo off
setlocal EnableExtensions DisableDelayedExpansion
if not "%~1"=="" goto pp_entry
if defined PLUGPET_BATCH_ACTIVE goto pp_entry
if defined CI goto pp_entry
set "PLUGPET_BATCH_ACTIVE=1"
call "%~f0"
set "PP_RC=%ERRORLEVEL%"
if not "%PP_RC%"=="0" echo [PlugPet] %~nx0 failed with code %PP_RC%. See the messages above.
pause
exit /b %PP_RC%

:pp_entry
setlocal EnableExtensions DisableDelayedExpansion
if /I "%~1"=="/?" goto usage
if /I "%~1"=="--help" goto usage
if /I "%~1"=="-h" goto usage

set "ROOT=%~dp0"
set "FW_DIR=%ROOT%ESP_Firmware"
set "TOOLS=%FW_DIR%\tools"
set "PORT=%~1"
set "BAUD=%~2"
set "STAGE_ONLY="
if /I "%~1"=="--stage" (
    set "STAGE_ONLY=1"
    set "PORT="
    set "BAUD="
)
if not defined PORT set "PORT=COM3"
if not defined BAUD set "BAUD=460800"

if not exist "%FW_DIR%" mkdir "%FW_DIR%"

rem ---- Locate Python 3 ----
set "PY_CMD="
if exist "%FW_DIR%\python\python.exe" (
    set PY_CMD="%FW_DIR%\python\python.exe"
    goto python_ready
)
py -3 -c "import sys" >nul 2>&1
if not errorlevel 1 set "PY_CMD=py -3"
if not defined PY_CMD (
    where python.exe 2>nul | findstr /i /v /l "WindowsApps" >nul
    if errorlevel 1 goto no_python
)
if not defined PY_CMD (
    python -c "import sys; sys.exit(0 if sys.version_info[0] == 3 else 1)" >nul 2>&1
    if not errorlevel 1 set "PY_CMD=python"
)
:no_python
if not defined PY_CMD (
    >&2 echo [FAIL] Python 3 was not found in PATH.
    >&2 echo        Install Python 3.7 or newer: https://www.python.org/downloads/
    exit /b 1
)

rem ---- Stage the newest build output into ESP_Firmware ----
:python_ready
if not exist "%TOOLS%\stage_fw.py" (
    >&2 echo [FAIL] Missing "%TOOLS%\stage_fw.py".
    exit /b 1
)
set "IDF_BUILD=%ROOT%..\ESP_drive\build"
set "PIO_BUILD=%ROOT%..\ESP_drive\.pio\build\esp32s3_n16r8"
if /I not "%~1"=="--stage" goto staged
if exist "%IDF_BUILD%\flasher_args.json" goto stage_idf
if exist "%PIO_BUILD%\firmware.bin" goto stage_pio
echo [stage] No build output found. Using the files already in ESP_Firmware.
goto staged

:stage_idf
echo [stage] ESP-IDF build: %IDF_BUILD%
%PY_CMD% "%TOOLS%\stage_fw.py" "%IDF_BUILD%" "%FW_DIR%"
if errorlevel 1 exit /b 1
goto staged

:stage_pio
echo [stage] PlatformIO build: %PIO_BUILD%
%PY_CMD% "%TOOLS%\stage_fw.py" "%PIO_BUILD%" "%FW_DIR%"
if errorlevel 1 exit /b 1

:staged
for %%F in (bootloader.bin partition-table.bin firmware.bin ota_data_initial.bin) do (
    if not exist "%FW_DIR%\%%F" (
        >&2 echo [FAIL] Missing "%FW_DIR%\%%F".
        >&2 echo        Build the firmware first, or use a complete release package.
        exit /b 1
    )
)

if defined STAGE_ONLY (
    echo [stage] Firmware folder is ready: %FW_DIR%
    exit /b 0
)

rem ---- Flash with the bundled esptool (no ESP-IDF required) ----
set "PYTHONPATH=%TOOLS%;%PYTHONPATH%"
%PY_CMD% -c "import esptool, serial" >nul 2>&1
if errorlevel 1 (
    >&2 echo [FAIL] Could not import esptool from "%TOOLS%".
    exit /b 1
)

echo [flash] ESP32-S3 firmware: %FW_DIR%
echo [flash] Port "%PORT%", baud "%BAUD%"
%PY_CMD% -m esptool --chip esp32s3 -p "%PORT%" -b "%BAUD%" --before default_reset --after hard_reset write_flash --flash_mode dio --flash_size 16MB --flash_freq 80m 0x0 "%FW_DIR%\bootloader.bin" 0x8000 "%FW_DIR%\partition-table.bin" 0x10000 "%FW_DIR%\firmware.bin" 0x3f0000 "%FW_DIR%\ota_data_initial.bin"
set "RC=%ERRORLEVEL%"
if not "%RC%"=="0" (
    >&2 echo [FAIL] Flash failed ^(exit %RC%^).
    >&2 echo        Close any program using %PORT%, then retry.
    exit /b %RC%
)
echo [flash] Done. The board restarts automatically.
exit /b 0

:usage
echo Usage: %~nx0 [--stage] [COM-port] [baud]
echo.
echo Flashes bootloader + partition table + application to an ESP32-S3.
echo Defaults: COM3 and 460800. --stage only copies the build into ESP_Firmware.
exit /b 0
