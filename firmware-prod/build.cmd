@echo off
setlocal
chcp 65001 >nul
set "PYTHONUTF8=1"
set "WAIT_ON_EXIT=1"
if /i "%~1"=="--no-pause" set "WAIT_ON_EXIT="
cd /d "%~dp0.." || goto failed
echo [1/2] 正在编译量产固件到工程根目录的 build/prod。无需连接设备，本步骤不会烧录。
set "IDF_TOOLS_PATH=C:\Espressif"
set "IDF_HOME=C:\Espressif\frameworks\esp-idf-v5.5.3"
set "PATH=C:\Espressif\python_env\idf5.5_py3.11_env\Scripts;%PATH%"
call "%IDF_HOME%\export.bat" || goto failed
python "%IDF_HOME%\tools\idf.py" -B build/prod -D "SDKCONFIG=%CD%/firmware-prod/config/sdkconfig.release.local" -D "SDKCONFIG_DEFAULTS=sdkconfig.defaults;firmware-prod/config/sdkconfig.release" build || goto failed
echo [2/2] 使用已有 flash.key 加密、校验并打包。
python -B firmware-prod\scripts\package.py || goto failed
echo.
echo 【成功】编译和加密完成。请忽略上方 ESP-IDF 的明文烧录提示。
echo 工厂明文（禁止外发）  "%~dp0private\esp32s3-21-amoled-ges-plain.bin"
echo 加密固件  "%~dp0customer\updater\esp32s3-21-amoled-ges-enc.bin"
echo Customer tools: "%~dp0customer\updater"
echo 新板首次烧录请双击 factory.cmd。不要外发 keys、private 或 build。
set "RESULT=0"
goto finish
:failed
echo.
echo 【失败】未完成本次发版。请查看上方错误，不要使用旧文件。
set "RESULT=1"
:finish
if defined WAIT_ON_EXIT pause
exit /b %RESULT%
