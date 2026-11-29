@echo off
rem MOON PHASE - Windows kit launcher (double-click)
chcp 65001 >nul
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0MoonPhaseTest.ps1" %*
pause
