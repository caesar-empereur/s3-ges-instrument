@echo off
setlocal
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0generate-fonts.ps1"
if errorlevel 1 (
    echo.
    echo Font generation failed.
    pause
    exit /b 1
)
echo.
echo Font generation completed.
pause
