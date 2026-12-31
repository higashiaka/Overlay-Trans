@echo off
setlocal
powershell.exe -NoProfile -ExecutionPolicy RemoteSigned -File "%~dp0Start-Live.ps1" %*
if errorlevel 1 pause
