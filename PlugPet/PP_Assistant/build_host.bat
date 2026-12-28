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
set "OUT=%~f1"
if not defined OUT set "OUT=%~dp0..\..\release"
if not exist "%OUT%\." mkdir "%OUT%"
if errorlevel 1 exit /b 1
set "CSC=%WINDIR%\Microsoft.NET\Framework64\v4.0.30319\csc.exe"
if not exist "%CSC%" (
    echo Missing .NET Framework 4.x x64 compiler.
    exit /b 1
)
pushd "%~dp0..\PP_Tray"
if errorlevel 1 exit /b 1
set "OBJ=%TEMP%\pp-%RANDOM%-%RANDOM%"
gcc -Os -Wall -c "%~dp0bridge.c" -o "%OBJ%.o"
if errorlevel 1 goto fail
windres -I. app.rc -O coff -o "%OBJ%.res"
if errorlevel 1 goto fail
g++ -std=c++17 -Os -s -shared -static -Wall main.cpp "%OBJ%.o" "%OBJ%.res" -o "%OBJ%.dll" -lshell32 -luser32 -ladvapi32
if errorlevel 1 goto fail
"%CSC%" /nologo /codepage:65001 /platform:x64 /optimize+ /r:System.Security.dll /r:System.Web.Extensions.dll /lib:"%WINDIR%\Microsoft.NET\Framework64\v4.0.30319\WPF" /r:System.Drawing.dll /r:System.Xaml.dll /r:WindowsBase.dll /r:PresentationCore.dll /r:PresentationFramework.dll /r:System.IO.Compression.dll /r:System.Windows.Forms.dll /target:winexe /win32icon:..\PP_Assistant\plugpet.ico /out:"%OBJ%.exe" "%~dp0Host.cs" "%~dp0BackgroundCast.cs" DesktopPackage.cs Updater.cs
if errorlevel 1 goto fail
copy /y "%OBJ%.dll" "%OUT%\PlugPetBus.dll" >nul
if errorlevel 1 goto fail
copy /y "%OBJ%.exe" "%OUT%\PlugPet.exe" >nul
if errorlevel 1 goto fail
del "%OBJ%.dll" "%OBJ%.exe" "%OBJ%.res" "%OBJ%.o"
popd
exit /b 0
:fail
popd
exit /b 1
