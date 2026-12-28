@echo off
call "%~dp0..\PP_Assistant\build_host.bat" %*
exit /b %errorlevel%
