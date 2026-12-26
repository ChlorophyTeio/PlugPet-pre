@echo off
setlocal
set "OUT=%~f1"
pushd "%~dp0"
if errorlevel 1 exit /b 1
if not defined OUT set "OUT=%CD%\..\release"
windres -I. app.rc -O coff -o "%TEMP%\plugpet-tray.res"
if errorlevel 1 goto fail
g++ -std=c++17 -Os -s -mwindows -static -Wall main.cpp "%TEMP%\plugpet-tray.res" -o "%OUT%\PlugPet.exe" -lshell32 -luser32 -ladvapi32
if errorlevel 1 goto fail
popd
exit /b 0
:fail
popd
exit /b 1
