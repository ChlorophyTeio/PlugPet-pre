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
where /q powershell.exe
if errorlevel 1 (
    >&2 echo [DL_SD] Windows PowerShell was not found.
    exit /b 1
)
if not exist "%~dp0DL_SD.ps1" (
    >&2 echo [DL_SD] Missing "%~dp0DL_SD.ps1".
    exit /b 1
)
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0DL_SD.ps1" %*
set "RC=%ERRORLEVEL%"
if not "%RC%"=="0" (
    >&2 echo [DL_SD] Failed ^(exit %RC%^).
    exit /b %RC%
)
echo [DL_SD] Resource sync completed.
exit /b 0

:usage
echo Usage: %~nx0 [COM-port] [-Full] [-Source "folder"] [-Baud number] [-ChunkSize number]
echo The default port is COM6. Unchanged resources are skipped unless -Full is passed.
exit /b 0
