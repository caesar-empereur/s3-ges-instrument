# LVGL 字体生成

字库脚本直接读取 `../i18n/translations.csv` 的 `zh_cn` 列，并自动提取、去重所有
非 ASCII 字符。字体文件夹中不再维护独立的中文字符清单。

增加或修改中文显示文本时，只需要编辑：

```text
../i18n/translations.csv
```

编辑 `generate-fonts.ps1` 末尾的字号列表，可以控制需要生成的字库大小：

```powershell
$FontSizes = @(18, 22, 28)
```

双击 `generate-fonts.cmd`，或在 PowerShell 中执行：

```powershell
.\generate-fonts.ps1
```

脚本会自动去重字符，并生成：

- `app-font-{字号}.c`
- `app-font.h`
- `app-font-sources.cmake`

通常直接双击 `../i18n/generate-i18n.cmd` 即可同时生成翻译代码和 LVGL 字库。

代码中包含 `app-font.h` 后，使用 `app_font_22`、`app_font_28` 等对应字体对象。`app_font_18` 仅包含启动页署名 `BRAND_CREATOR` 的字符。

生成字体需要安装 Node.js；脚本通过 `npx lv_font_conv` 调用字体转换工具。
