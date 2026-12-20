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
setlocal
if /i "%~1"=="--help" goto usage
if not "%~2"=="" goto invalid
set "target=%~1"
if not defined target set "target=both"
if /i "%target%"=="both" goto push
if /i "%target%"=="pre" goto push
if /i "%target%"=="main" goto push
goto invalid

:push
pushd "%~dp0" || exit /b 1
set "commit="
for /f "delims=" %%I in ('git rev-parse --verify HEAD') do set "commit=%%I"
if not defined commit (
    echo [Git] Cannot resolve HEAD. Check that Git is installed and the repository is available.
    popd
    exit /b 1
)
set "failed=0"
if /i not "%target%"=="main" (
    git push https://github.com/yukModule/PlugPet.git "%commit%:refs/heads/pre"
    if errorlevel 1 set "failed=1"
)
if /i not "%target%"=="pre" (
    git push https://github.com/ChlorophyTeio/PlugPet-pre.git "%commit%:refs/heads/main"
    if errorlevel 1 set "failed=1"
)
popd
exit /b %failed%

:invalid
echo [Git] Invalid arguments.
call :usage
exit /b 2

:usage
echo Usage: %~nx0 [both^|pre^|main]
echo Push the current commit. The default is both repositories.
exit /b 0
