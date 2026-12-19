@echo off
setlocal
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0play.ps1" -Mode Archers
if errorlevel 1 pause
