@echo off
rem Usage: flash.bat [COM port], defaults to COM6.
setlocal
where idf.py >nul 2>&1
if errorlevel 1 (
    echo Open an ESP-IDF Command Prompt or run the ESP-IDF export.bat first.
    exit /b 1
)
pushd "%~dp0" || exit /b 1
set "PORT=%~1"
if not defined PORT set "PORT=COM6"
idf.py -p "%PORT%" -b 460800 flash
set "RESULT=%errorlevel%"
popd
exit /b %RESULT%
