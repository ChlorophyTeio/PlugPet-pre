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
setlocal EnableExtensions DisableDelayedExpansion
if /I "%~1"=="/?" goto usage
if /I "%~1"=="--help" goto usage
if not "%~2"=="" goto bad_args

set "OUT=%~f1"
if not defined OUT for %%I in ("%~dp0..\release") do set "OUT=%%~fI"
where /q cmake.exe
if errorlevel 1 (
    >&2 echo [FAIL] cmake.exe was not found. Add CMake and MinGW-w64 to PATH.
    exit /b 1
)
if not defined CMAKE_BUILD_PARALLEL_LEVEL set "CMAKE_BUILD_PARALLEL_LEVEL=8"

pushd "%~dp0"
if errorlevel 1 exit /b 1
set "STEP=Configure PC_Assistant"
echo [build] %STEP%
cmake.exe -S . -B build -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release
if not "%ERRORLEVEL%"=="0" goto fail

set "STEP=Compile PC_Assistant"
echo [build] %STEP%
cmake.exe --build build
if not "%ERRORLEVEL%"=="0" goto fail

set "STEP=Publish PC_Assistant.exe"
set "EXE=%CD%\release\PC_Assistant.exe"
for %%I in ("%OUT%\PC_Assistant.exe") do set "PUBLISHED=%%~fI"
if not exist "%EXE%" (
    >&2 echo [FAIL] Build did not produce "%EXE%".
    popd
    exit /b 1
)
if /I "%PUBLISHED%"=="%EXE%" goto done
if not exist "%OUT%\." (
    mkdir "%OUT%"
    if errorlevel 1 goto fail
)
copy /Y "%EXE%" "%PUBLISHED%" >nul
if not "%ERRORLEVEL%"=="0" goto fail

:done
echo [OK] "%PUBLISHED%"
popd
exit /b 0

:fail
set "RC=%ERRORLEVEL%"
>&2 echo [FAIL] %STEP% ^(exit %RC%^).
popd
exit /b %RC%

:bad_args
>&2 echo [FAIL] Expected at most one output directory.
call :usage
exit /b 2

:usage
echo Usage: %~nx0 [output-directory]
echo Defaults to the repository release directory. Set CMAKE_BUILD_PARALLEL_LEVEL to change job count.
exit /b 0
