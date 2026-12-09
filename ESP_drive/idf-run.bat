@echo off
rem Internal entry point shared by build.bat, flash.bat and monitor.bat.
setlocal EnableExtensions DisableDelayedExpansion
pushd "%~dp0"
if errorlevel 1 exit /b 1

if defined IDF_PATH if exist "%IDF_PATH%\tools\idf.py" goto python
where /q idf.py
if errorlevel 1 goto no_idf
set "IDF_RUN=idf.py"
goto run

:python
set "PYTHON=python.exe"
if defined IDF_PYTHON_ENV_PATH if exist "%IDF_PYTHON_ENV_PATH%\Scripts\python.exe" (
    set "PYTHON=%IDF_PYTHON_ENV_PATH%\Scripts\python.exe"
)
where /q "%PYTHON%"
if errorlevel 1 if not exist "%PYTHON%" goto no_idf
set IDF_RUN="%PYTHON%" "%IDF_PATH%\tools\idf.py"

:run
%IDF_RUN% %*
set "RC=%ERRORLEVEL%"
if not "%RC%"=="0" >&2 echo [ESP-IDF] idf.py failed ^(exit %RC%^).
popd
exit /b %RC%

:no_idf
>&2 echo [FAIL] ESP-IDF environment not found. Open its command prompt or run export.bat.
popd
exit /b 1
