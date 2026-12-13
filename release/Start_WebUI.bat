@echo off
setlocal EnableExtensions DisableDelayedExpansion
rem 0.0.0.0 = all interfaces (HTTP.sys wildcard); 127.0.0.1 = local only.
set "WEBUI_HOST=0.0.0.0"
set "WEBUI_PORT=8765"

title PlugPet WebUI
set "WEBUI_NO_BROWSER="
if /i "%~1"=="--no-browser" set "WEBUI_NO_BROWSER=1"
"%~dp0PlugPetWeb.exe"
if errorlevel 1 (
    if not defined WEBUI_NO_BROWSER pause
    exit /b 1
)
