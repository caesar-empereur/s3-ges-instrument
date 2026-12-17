@echo off
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0generate-i18n.ps1" -GenerateFonts
if errorlevel 1 pause
