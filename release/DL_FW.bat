@echo off
setlocal EnableExtensions DisableDelayedExpansion
if not exist "%~dp0PlugPetFlash.exe" (
    echo [FAIL] Missing PlugPetFlash.exe. Extract the entire release folder.
    if "%~1"=="" pause
    exit /b 1
)
"%~dp0PlugPetFlash.exe" --mode normal %*
set "RC=%ERRORLEVEL%"
if "%~1"=="" pause
exit /b %RC%
