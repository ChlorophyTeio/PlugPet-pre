@echo off
setlocal
set "OUT=%~f1"
pushd "%~dp0"
if errorlevel 1 exit /b 1
if not defined OUT set "OUT=%CD%\..\..\release"
"%WINDIR%\Microsoft.NET\Framework64\v4.0.30319\csc.exe" /nologo /codepage:65001 /platform:x64 /optimize+ /r:System.Web.Extensions.dll /r:System.IO.Compression.dll /r:System.Drawing.dll /r:System.Windows.Forms.dll /target:winexe /win32icon:..\PC_Assistant\app\plugpet.ico /out:"%OUT%\PlugPetUpdate.exe" DesktopPackage.cs Updater.cs
if errorlevel 1 goto fail
windres -I. app.rc -O coff -o "%TEMP%\plugpet-tray.res"
if errorlevel 1 goto fail
g++ -std=c++17 -Os -s -mwindows -static -Wall main.cpp "%TEMP%\plugpet-tray.res" -o "%OUT%\PlugPet.new.exe" -lshell32 -luser32 -ladvapi32
if errorlevel 1 goto fail
rem Replace the file with a fresh build inheriting the output directory label.
move /y "%OUT%\PlugPet.new.exe" "%OUT%\PlugPet.exe" >nul
if errorlevel 1 goto fail
popd
exit /b 0
:fail
popd
exit /b 1
