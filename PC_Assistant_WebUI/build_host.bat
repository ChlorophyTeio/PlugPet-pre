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
if not defined OUT set "OUT=%~dp0..\release"
if not exist "%OUT%\." mkdir "%OUT%"
if errorlevel 1 exit /b 1
set "CSC=%WINDIR%\Microsoft.NET\Framework64\v4.0.30319\csc.exe"
if not exist "%CSC%" (
    echo Missing .NET Framework 4.x x64 compiler.
    exit /b 1
)
gcc -Os -Wall -shared -s "%~dp0bridge.c" -o "%OUT%\PlugPetBus.dll" -luser32
if errorlevel 1 exit /b 1
"%CSC%" /nologo /codepage:65001 /platform:x64 /optimize+ /r:System.Security.dll /r:System.Web.Extensions.dll /lib:"%WINDIR%\Microsoft.NET\Framework64\v4.0.30319\WPF" /r:System.Drawing.dll /r:System.Xaml.dll /r:WindowsBase.dll /r:PresentationCore.dll /r:PresentationFramework.dll /out:"%OUT%\PlugPetWeb.exe" "%~dp0Host.cs" "%~dp0BackgroundCast.cs"
exit /b %errorlevel%
