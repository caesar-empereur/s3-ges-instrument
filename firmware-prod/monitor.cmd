@echo off
setlocal
chcp 65001 >nul
set "PYTHONUTF8=1"
"C:\Espressif\python_env\idf5.5_py3.11_env\Scripts\python.exe" -B "%~dp0scripts\monitor.py"
if not errorlevel 1 exit /b 0
echo 请检查 USB 连接，关闭其他串口监视器后重试。
pause
exit /b 1
