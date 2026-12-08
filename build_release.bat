@echo off
rem Build PC_Monitor + M/R plugins and assemble the release in test\E_Mon.
rem Layout: M_patch/<name>/ and R_patch/<name>/ each hold the DLL + <name>_config.json.
setlocal
set "SHELL=cmd.exe"
cd /d "%~dp0"

echo [1/5] build M plugin (Activity Monitor)...
pushd "PC_Patch\M_patch\Activity Monitor"
make SHELL=cmd.exe
if errorlevel 1 goto fail
popd

echo [2/5] build M plugin (Watching Monitor)...
pushd "PC_Patch\M_patch\Watching Monitor"
make SHELL=cmd.exe
if errorlevel 1 goto fail
popd

echo [3/5] build R plugin (Letter Rain)...
pushd "PC_Patch\R_patch\Letter Rain"
make SHELL=cmd.exe
if errorlevel 1 goto fail
popd

echo [4/5] build R plugin (Coin Rain)...
pushd "PC_Patch\R_patch\Coin Rain"
make SHELL=cmd.exe
if errorlevel 1 goto fail
popd

echo [5/5] build PC_Monitor...
pushd "PC_Monitor"
make SHELL=cmd.exe
if errorlevel 1 goto fail
popd

if not exist "test\E_Mon\M_patch\activity" mkdir "test\E_Mon\M_patch\activity"
if not exist "test\E_Mon\M_patch\watching" mkdir "test\E_Mon\M_patch\watching"
if not exist "test\E_Mon\R_patch\letter_rain" mkdir "test\E_Mon\R_patch\letter_rain"
if not exist "test\E_Mon\R_patch\coin_rain" mkdir "test\E_Mon\R_patch\coin_rain"

copy /Y "PC_Monitor\main.exe" "test\E_Mon\main.exe" >nul
copy /Y "PC_Patch\M_patch\Activity Monitor\m_activity.dll" "test\E_Mon\M_patch\activity\m_activity.dll" >nul
copy /Y "PC_Patch\M_patch\Watching Monitor\m_watching.dll" "test\E_Mon\M_patch\watching\m_watching.dll" >nul
copy /Y "PC_Patch\R_patch\Letter Rain\letter_rain.dll" "test\E_Mon\R_patch\letter_rain\letter_rain.dll" >nul
copy /Y "PC_Patch\R_patch\Coin Rain\coin_rain.dll" "test\E_Mon\R_patch\coin_rain\coin_rain.dll" >nul

rem 首次装配时复制配置模板；已存在则保留用户修改
if not exist "test\E_Mon\M_patch\activity\activity_config.json" copy "PC_Patch\M_patch\Activity Monitor\activity_config.json" "test\E_Mon\M_patch\activity\activity_config.json" >nul
if not exist "test\E_Mon\M_patch\watching\watching_config.json" copy "PC_Patch\M_patch\Watching Monitor\watching_config.json" "test\E_Mon\M_patch\watching\watching_config.json" >nul
if not exist "test\E_Mon\R_patch\letter_rain\letter_rain_config.json" copy "PC_Patch\R_patch\Letter Rain\letter_rain_config.json" "test\E_Mon\R_patch\letter_rain\letter_rain_config.json" >nul
if not exist "test\E_Mon\R_patch\coin_rain\coin_rain_config.json" copy "PC_Patch\R_patch\Coin Rain\coin_rain_config.json" "test\E_Mon\R_patch\coin_rain\coin_rain_config.json" >nul

rem PC_Assistant 的监控助手配置也读取 test\E_Ass\PC_Monitor；同步 exe/DLL
if exist "test\E_Ass" (
    if not exist "test\E_Ass\PC_Monitor\M_patch\activity" mkdir "test\E_Ass\PC_Monitor\M_patch\activity"
    if not exist "test\E_Ass\PC_Monitor\M_patch\watching" mkdir "test\E_Ass\PC_Monitor\M_patch\watching"
    if not exist "test\E_Ass\PC_Monitor\R_patch\letter_rain" mkdir "test\E_Ass\PC_Monitor\R_patch\letter_rain"
    if not exist "test\E_Ass\PC_Monitor\R_patch\coin_rain" mkdir "test\E_Ass\PC_Monitor\R_patch\coin_rain"
    copy /Y "PC_Monitor\main.exe" "test\E_Ass\PC_Monitor\main.exe" >nul
    copy /Y "PC_Patch\M_patch\Activity Monitor\m_activity.dll" "test\E_Ass\PC_Monitor\M_patch\activity\m_activity.dll" >nul
    copy /Y "PC_Patch\M_patch\Watching Monitor\m_watching.dll" "test\E_Ass\PC_Monitor\M_patch\watching\m_watching.dll" >nul
    copy /Y "PC_Patch\R_patch\Letter Rain\letter_rain.dll" "test\E_Ass\PC_Monitor\R_patch\letter_rain\letter_rain.dll" >nul
    copy /Y "PC_Patch\R_patch\Coin Rain\coin_rain.dll" "test\E_Ass\PC_Monitor\R_patch\coin_rain\coin_rain.dll" >nul
    if not exist "test\E_Ass\PC_Monitor\config.json" copy "test\E_Mon\config.json" "test\E_Ass\PC_Monitor\config.json" >nul
    if not exist "test\E_Ass\PC_Monitor\M_patch\activity\activity_config.json" copy "test\E_Mon\M_patch\activity\activity_config.json" "test\E_Ass\PC_Monitor\M_patch\activity\activity_config.json" >nul
    if not exist "test\E_Ass\PC_Monitor\M_patch\watching\watching_config.json" copy "test\E_Mon\M_patch\watching\watching_config.json" "test\E_Ass\PC_Monitor\M_patch\watching\watching_config.json" >nul
    if not exist "test\E_Ass\PC_Monitor\R_patch\letter_rain\letter_rain_config.json" copy "test\E_Mon\R_patch\letter_rain\letter_rain_config.json" "test\E_Ass\PC_Monitor\R_patch\letter_rain\letter_rain_config.json" >nul
    if not exist "test\E_Ass\PC_Monitor\R_patch\coin_rain\coin_rain_config.json" copy "test\E_Mon\R_patch\coin_rain\coin_rain_config.json" "test\E_Ass\PC_Monitor\R_patch\coin_rain\coin_rain_config.json" >nul
)

echo.
echo [OK] release ready: test\E_Mon (mirrored to test\E_Ass\PC_Monitor)
exit /b 0

:fail
echo [FAIL] build failed
exit /b 1
