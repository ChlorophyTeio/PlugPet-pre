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
if not "%~2"=="" goto bad_args

set "OUT=%~f1"
if not defined OUT for %%I in ("%~dp0release") do set "OUT=%%~fI"
set "MON=%OUT%\PP_Monitor"
set "MAKE_EXE=mingw32-make.exe"
where /q "%MAKE_EXE%"
if errorlevel 1 (
    set "MAKE_EXE=make.exe"
    where /q make.exe
    if errorlevel 1 (
        >&2 echo [FAIL] GNU Make was not found. Add MinGW-w64 to PATH.
        exit /b 1
    )
)

pushd "%~dp0"
if errorlevel 1 exit /b 1
set "ROOT=%CD%"
set "SRC=%CD%\PlugPet"
set "STEP=Build plugins"
call :plugins build
if not "%ERRORLEVEL%"=="0" goto fail
set "STEP=Build PP_Monitor"
call :build "%SRC%\PP_Monitor"
if not "%ERRORLEVEL%"=="0" goto fail

set "STEP=Prepare release directory"
if not exist "%MON%\." (
    mkdir "%MON%"
    if errorlevel 1 goto fail
)
set "STEP=Publish plugins"
call :plugins publish
if not "%ERRORLEVEL%"=="0" goto fail

set "STEP=Publish PP_Monitor"
call :copy_file "%SRC%\PP_Monitor\PP_Monitor.exe" "%MON%\PP_Monitor.exe"
if not "%ERRORLEVEL%"=="0" goto fail
call :seed "%ROOT%\release\PP_Monitor\config.json" "%MON%\config.json"
if not "%ERRORLEVEL%"=="0" goto fail
set "STEP=Build PlugPet and publish WebUI"
call "%SRC%\PP_Assistant\build_host.bat" "%OUT%"
if not "%ERRORLEVEL%"=="0" goto fail
call :copy_file "%SRC%\PP_Assistant\PP_Assistant.html" "%OUT%\PP_Assistant.html"
if not "%ERRORLEVEL%"=="0" goto fail
call :seed "%ROOT%\release\Start_WebUI.bat" "%OUT%\Start_WebUI.bat"
if not "%ERRORLEVEL%"=="0" goto fail
set "STEP=Seed release resources"
call :seed "%ROOT%\release\README.md" "%OUT%\README.md"
if not "%ERRORLEVEL%"=="0" goto fail
if /I "%OUT%"=="%ROOT%\release" goto done
set "STEP=Package firmware and OTA resources"
for %%F in (PlugPetFlash.exe NETWORK.md) do (
    call :copy_file "%ROOT%\release\%%F" "%OUT%\%%F"
    if errorlevel 1 goto fail
)
if not exist "%OUT%\PP_Firmware\." mkdir "%OUT%\PP_Firmware"
for %%F in (firmware.bin TF_GPIO.md) do (
    call :copy_file "%ROOT%\release\PP_Firmware\%%F" "%OUT%\PP_Firmware\%%F"
    if errorlevel 1 goto fail
)
if exist "%OUT%\sdcard\." goto done
xcopy "%ROOT%\release\sdcard\*" "%OUT%\sdcard" /E /I /Y /Q >nul
if not "%ERRORLEVEL%"=="0" goto fail

:done
set "STEP=Refresh desktop release manifest"
powershell.exe -NoProfile -NonInteractive -Command "$ErrorActionPreference='Stop'; $out=$env:OUT; $m=Get-Content -Raw -LiteralPath (Join-Path $env:ROOT 'release\manifest.json')|ConvertFrom-Json; function Get-ReleaseDigest($file){$sha=[Security.Cryptography.SHA256]::Create(); try{[BitConverter]::ToString($sha.ComputeHash([IO.File]::ReadAllBytes((Join-Path $out $file)))).Replace('-','').ToLowerInvariant()}finally{$sha.Dispose()}}; $m.htmlSha256=Get-ReleaseDigest 'PP_Assistant.html'; $m.hostSha256=Get-ReleaseDigest 'PlugPet.exe'; $m.firmwareSha256=Get-ReleaseDigest 'PP_Firmware\firmware.bin'; [IO.File]::WriteAllText((Join-Path $out 'manifest.json'),((($m|ConvertTo-Json) -replace [char]13,'' )+[char]10))"
if errorlevel 1 goto fail
echo [OK] Release assembled at "%OUT%"
popd
exit /b 0

:plugins
call :plugin "%~1" "M_patch\Activity Monitor" "M_patch\activity" m_activity.dll activity_config.json
if not "%ERRORLEVEL%"=="0" exit /b %ERRORLEVEL%
call :plugin "%~1" "M_patch\Watching Monitor" "M_patch\watching" m_watching.dll watching_config.json
if not "%ERRORLEVEL%"=="0" exit /b %ERRORLEVEL%
call :plugin "%~1" "R_patch\Typewriter" "R_patch\typewriter" typewriter.dll typewriter_config.json
if not "%ERRORLEVEL%"=="0" exit /b %ERRORLEVEL%
call :plugin "%~1" "R_patch\Letter Rain" "R_patch\letter_rain" letter_rain.dll letter_rain_config.json
if not "%ERRORLEVEL%"=="0" exit /b %ERRORLEVEL%
call :plugin "%~1" "R_patch\Coin Rain" "R_patch\coin_rain" coin_rain.dll coin_rain_config.json
if not "%ERRORLEVEL%"=="0" exit /b %ERRORLEVEL%
call :plugin "%~1" "R_patch\Response" "R_patch\response" response.dll response_config.json
exit /b %ERRORLEVEL%

:plugin
set "SOURCE=%SRC%\PP_Patch\%~2"
if /I "%~1"=="build" goto build_plugin
set "DEST=%MON%\%~3"
if not exist "%DEST%\." (
    mkdir "%DEST%"
    if errorlevel 1 exit /b 1
)
call :copy_file "%SOURCE%\%~4" "%DEST%\%~4"
if not "%ERRORLEVEL%"=="0" exit /b %ERRORLEVEL%
call :seed "%SOURCE%\%~5" "%DEST%\%~5"
exit /b %ERRORLEVEL%

:build_plugin
call :build "%SOURCE%"
exit /b %ERRORLEVEL%

:build
echo [build] "%~1"
"%MAKE_EXE%" -C "%~1" SHELL=cmd.exe
exit /b %ERRORLEVEL%

:seed
if exist "%~2" exit /b 0
call :copy_file "%~1" "%~2"
exit /b %ERRORLEVEL%

:copy_file
if not exist "%~1" (
    >&2 echo [FAIL] Missing file "%~1".
    exit /b 1
)
if /I "%~f1"=="%~f2" exit /b 0
copy /Y "%~1" "%~2" >nul
exit /b %ERRORLEVEL%

:fail
set "RC=%ERRORLEVEL%"
>&2 echo [FAIL] %STEP% ^(exit %RC%^).
popd
exit /b %RC%

:bad_args
>&2 echo [FAIL] Expected at most one output directory.
call :usage
exit /b 2

:usage
echo Usage: %~nx0 [output-directory]
echo Defaults to release. Existing monitor settings, plugin settings and sdcard content are preserved.
exit /b 0
