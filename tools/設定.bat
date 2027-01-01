@echo off
rem BonDriverProxyEx settings editor (double click)
set "PS=powershell"
where pwsh >nul 2>nul && set "PS=pwsh"
start "" %PS% -NoProfile -ExecutionPolicy Bypass -STA -WindowStyle Hidden -File "%~dp0Settings.ps1"
