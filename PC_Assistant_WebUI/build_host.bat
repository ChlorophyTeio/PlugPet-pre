@echo off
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
"%CSC%" /nologo /codepage:65001 /platform:x64 /optimize+ /r:System.Web.Extensions.dll /out:"%OUT%\PlugPetWeb.exe" "%~dp0Host.cs"
exit /b %errorlevel%
