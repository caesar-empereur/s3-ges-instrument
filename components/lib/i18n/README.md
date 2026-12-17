# UI 多语言维护说明

`translations.csv` 是中英文显示文本的唯一人工维护文件。

增加或修改界面文本时，只需要编辑 `translations.csv`：

```csv
id,zh_cn,en
MENU_LANGUAGE_SETTINGS,"语言设置","Language"
```

- `id` 是代码使用的固定文本 ID，已经投入使用后不要随意修改。
- `zh_cn` 是中文显示文本。
- `en` 是英文显示文本。

修改完成后，双击 `generate-i18n.cmd`。脚本会自动生成：

- `i18n-generated.h`：文本 ID 枚举。
- `i18n-generated.c`：供固件使用的中英文字符串表。
- 当前配置的 LVGL 中文字库文件，字体脚本直接读取 `zh_cn` 列。

`i18n-generated.h` 和 `i18n-generated.c` 都是生成文件，不要手动维护，
否则下次执行脚本时修改会被覆盖。

界面代码通过文本 ID 获取当前语言文本：

```c
lv_label_set_text(label, i18n_get(I18N_MENU_LANGUAGE_SETTINGS));
```

中文是默认语言，也是缺失翻译时的备用语言。
