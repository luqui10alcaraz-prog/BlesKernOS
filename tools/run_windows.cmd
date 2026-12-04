@echo off
powershell.exe -NoLogo -NoProfile -ExecutionPolicy Bypass -File "%~dp0run_windows.ps1" %*
exit /b %ERRORLEVEL%
