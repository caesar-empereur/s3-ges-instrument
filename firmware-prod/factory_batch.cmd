@echo off
setlocal
chcp 65001 >nul
set "PYTHONUTF8=1"
"C:\Espressif\python_env\idf5.5_py3.11_env\Scripts\python.exe" -B "%~dp0scripts\factory_batch.py" %*
set "RESULT=%errorlevel%"
if "%~1"=="" pause
exit /b %RESULT%
