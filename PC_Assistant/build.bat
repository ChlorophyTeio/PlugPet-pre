@echo off
rem Configure and build PC_Assistant (MinGW Makefiles).
setlocal
cd /d "%~dp0"

if not exist build mkdir build
cmake -S . -B build -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release
if errorlevel 1 goto fail
cmake --build build -j 8
if errorlevel 1 goto fail
if not exist "..\test\E_Ass" mkdir "..\test\E_Ass"
copy /Y "release\PC_Assistant.exe" "..\test\E_Ass\PC_Assistant.exe" >nul
if errorlevel 1 goto fail
echo.
echo [OK] release\PC_Assistant.exe  ^(deployed to test\E_Ass^)
exit /b 0

:fail
echo [FAIL] build failed
exit /b 1
