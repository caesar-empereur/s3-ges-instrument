@echo off
setlocal
chcp 65001 >nul
set "PYTHONUTF8=1"
set "PY=C:\Espressif\python_env\idf5.5_py3.11_env\Scripts\python.exe"
if not "%~1"=="" goto cli
echo 【新板首次烧录】整片固件和 Flash 密钥
echo 选择和确认设备时，可输入 COM 端口（如 COM47）或列表编号（如 1、2）。
echo 正在离线核对上次构建的固件和密钥。此时不会写入设备。
"%PY%" -B "%~dp0scripts\factory.py" --interactive
set "RESULT=%errorlevel%"
if not "%RESULT%"=="0" echo 请查看上方具体提示。若已开始写入 eFuse，请勿重烧，可双击 verify.cmd 验证。
pause
exit /b %RESULT%
:cli
"%PY%" -B "%~dp0scripts\factory.py" %*
exit /b %errorlevel%
