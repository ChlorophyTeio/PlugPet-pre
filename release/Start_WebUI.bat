@echo off
setlocal EnableExtensions DisableDelayedExpansion
rem 0.0.0.0 = all interfaces (HTTP.sys wildcard); 127.0.0.1 = local only.
set "WEBUI_HOST=0.0.0.0"
set "WEBUI_PORT=8765"
if exist "%~dp0webui.port" set /p WEBUI_PORT=<"%~dp0webui.port"
if exist "%~dp0PlugPet.ini" (
    findstr /i /x "Lan=0" "%~dp0PlugPet.ini" >nul && set "WEBUI_HOST=127.0.0.1"
)

title PlugPet WebUI
set "WEBUI_NO_BROWSER="
if /i "%~1"=="--no-browser" set "WEBUI_NO_BROWSER=1"
if not exist "%~dp0PlugPetWeb.exe" goto missing
if /i "%~1"=="--stop" goto stop
if not exist "%~dp0PC_Assistant.html" goto missing
"%~dp0PlugPetWeb.exe"
if "%ERRORLEVEL%"=="0" exit /b 0
echo [FAIL] Check .NET Framework 4.8 x64, port %WEBUI_PORT% and access permissions.
goto failed
:stop
"%~dp0PlugPetWeb.exe" --stop
exit /b %ERRORLEVEL%
:missing
echo [FAIL] Missing PlugPetWeb.exe or PC_Assistant.html. Extract the entire release folder.
:failed
if not defined WEBUI_NO_BROWSER pause
exit /b 1
