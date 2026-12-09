@echo off
rem Build the Windows assistant, plugin host and four plugins.
setlocal
set "OUT=%~f1"
cd /d "%~dp0"
set "ROOT=%CD%"
if not defined OUT set "OUT=%ROOT%\release"
set "MON=%OUT%\PC_Monitor"

call :plugin "M_patch\Activity Monitor" "M_patch\activity" m_activity.dll activity_config.json
if errorlevel 1 goto fail
call :plugin "M_patch\Watching Monitor" "M_patch\watching" m_watching.dll watching_config.json
if errorlevel 1 goto fail
call :plugin "R_patch\Letter Rain" "R_patch\letter_rain" letter_rain.dll letter_rain_config.json
if errorlevel 1 goto fail
call :plugin "R_patch\Coin Rain" "R_patch\coin_rain" coin_rain.dll coin_rain_config.json
if errorlevel 1 goto fail
call :build "%ROOT%\PC_Monitor"
if errorlevel 1 goto fail
copy /Y "%ROOT%\PC_Monitor\main.exe" "%MON%\main.exe" >nul
if errorlevel 1 goto fail
if not exist "%MON%\config.json" (
    copy /Y "%ROOT%\release\PC_Monitor\config.json" "%MON%\config.json" >nul
    if errorlevel 1 goto fail
)
if /I not "%OUT%"=="%ROOT%\release" (
    if not exist "%OUT%\sdcard\" (
        xcopy "%ROOT%\release\sdcard\*" "%OUT%\sdcard\" /E /I /Y /Q >nul
        if errorlevel 1 goto fail
    )
)
call "%ROOT%\PC_Assistant\build.bat" "%OUT%"
if errorlevel 1 goto fail
echo [OK] Release assembled at "%OUT%"
exit /b 0

:plugin
set "SOURCE=%ROOT%\PC_Patch\%~1"
set "DEST=%MON%\%~2"
call :build "%SOURCE%"
if errorlevel 1 exit /b 1
if not exist "%DEST%\" (
    mkdir "%DEST%"
    if errorlevel 1 exit /b 1
)
copy /Y "%SOURCE%\%~3" "%DEST%\%~3" >nul
if errorlevel 1 exit /b 1
if not exist "%DEST%\%~4" (
    copy /Y "%SOURCE%\%~4" "%DEST%\%~4" >nul
    if errorlevel 1 exit /b 1
)
exit /b 0

:build
pushd "%~1"
if errorlevel 1 exit /b 1
make SHELL=cmd.exe
set "RC=%ERRORLEVEL%"
popd
exit /b %RC%

:fail
echo [FAIL] Build or release assembly failed.
exit /b 1
