@echo off
setlocal
cd /d "%~dp0"
set "PYTHONUTF8=1"
"C:\Espressif\python_env\idf5.5_py3.11_env\Scripts\python.exe" -B scripts\release_archive.py
set "RESULT=%errorlevel%"
if not "%RESULT%"=="0" echo Registration failed. Check the output above.
if "%~1"=="" pause
exit /b %RESULT%
