@echo off
rem Configure and build PC_Assistant (MinGW Makefiles).
setlocal
set "OUT=%~dp0..\release"
if not "%~1"=="" set "OUT=%~f1"
cd /d "%~dp0"

if not exist build mkdir build
cmake -S . -B build -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release
if errorlevel 1 goto fail
cmake --build build -j 8
if errorlevel 1 goto fail
if not exist "%OUT%\" (
    mkdir "%OUT%"
    if errorlevel 1 goto fail
)
copy /Y "release\PC_Assistant.exe" "%OUT%\PC_Assistant.exe" >nul
if errorlevel 1 goto fail
echo [OK] "%OUT%\PC_Assistant.exe"
exit /b 0

:fail
echo [FAIL] build failed
exit /b 1
