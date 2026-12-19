@echo off
setlocal
echo Power off, REMOVE the TF card, then reconnect the board before flashing.
echo This meter test requires an EMPTY socket.
call "%~dp0TF_DIAG.bat" "%~1" gpio
exit /b %errorlevel%
