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
if not "%~3"=="" (
    >&2 echo [FAIL] Expected a serial port and an optional baud rate.
    call :usage
    exit /b 2
)
set "PORT=%~1"
set "BAUD=%~2"
if not defined PORT set "PORT=COM6"
if not defined BAUD set "BAUD=460800"

echo [flash] Port "%PORT%", baud "%BAUD%"
call "%~dp0idf-run.bat" -p "%PORT%" -b "%BAUD%" flash
exit /b %ERRORLEVEL%

:usage
echo Usage: %~nx0 [COM-port] [baud]
echo Defaults: COM6 and 460800.
exit /b 0
