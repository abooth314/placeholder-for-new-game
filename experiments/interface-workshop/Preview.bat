@echo off
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0Build.ps1" -Preview %*
if errorlevel 1 pause
