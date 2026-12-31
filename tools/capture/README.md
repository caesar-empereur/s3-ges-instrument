# Windows 主机截图

仅供开发机使用。使用工程的 LVGL 和组件源码，主机桩模拟传感器、NVS、任务与无线状态。运行不会访问串口。地图目录在 main.cpp 中，仅读取 D:/map/bin 下的 shenzhen-0-17 和 quanguo-11。启动界面和地图载入适配代码由 CMake 在 build/capture 内生成。修改工程后请重新配置。

在工程根目录用 PowerShell 7 执行以下命令。依赖 MinGW 13、CMake、Ninja、Python 3.11 和 Pillow。当前机器已在 build/cap_py 安装 Pillow。输出会更新同名截图、索引和两个 ZIP，请另存个人修改。

```powershell
$env:Path="C:\Qt\Tools\mingw1310_64\bin;C:\Qt\Tools\Ninja;C:\Qt\Tools\CMake_64\bin;C:\Espressif\python_env\idf5.5_py3.11_env\Scripts;$env:Path"
cmake -S tools/capture -B build/capture -G Ninja
cmake --build build/capture -j 12
if ($LASTEXITCODE) { throw "Capture build failed" }
foreach ($lang in 'zh','en') {
  foreach ($mode in 'main','panels','gps','radar') {
    $dir="build/ui-archive/$lang/$mode"
    New-Item -ItemType Directory -Force $dir | Out-Null
    $options=@()
    if ($mode -ne 'main') { $options+=$mode }
    if ($lang -eq 'en') { $options+='en' }
    Push-Location $dir
    try {
      ../../../capture/cap.exe @options > run.log
      if ($LASTEXITCODE) { throw "Capture failed: $lang $mode" }
    } finally { Pop-Location }
  }
}
$env:PYTHONPATH="build/cap_py"
python tools/capture/export.py
```

导出时按帧像素去重。页面名称、推荐图、菜单分类和取样数值在 export.py 中维护。更改菜单结构或仪表量程时需同步检查这些映射。行车信息页时钟使用运行时的系统时间。
