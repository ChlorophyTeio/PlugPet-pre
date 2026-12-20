@echo off
setlocal
"%~dp0PlugPetWeb.exe" --stop
if "%ERRORLEVEL%"=="0" exit /b 0
echo [FAIL] Please check PlugPetWeb.exe and .NET Framework 4.8 x64.
pause
exit /b 1
