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
