@echo off
setlocal
pushd "%~dp0"
if errorlevel 1 exit /b 1
set "TEST=%TEMP%\pp-update-%RANDOM%-%RANDOM%.exe"
"%WINDIR%\Microsoft.NET\Framework64\v4.0.30319\csc.exe" /nologo /codepage:65001 /platform:x64 /optimize+ /r:System.Web.Extensions.dll /r:System.IO.Compression.dll /r:System.Drawing.dll /r:System.Windows.Forms.dll /out:"%TEST%" DesktopPackage.cs PackageTests.cs
if errorlevel 1 exit /b 1
"%TEST%" %*
set "RC=%ERRORLEVEL%"
del "%TEST%"
popd
exit /b %RC%
