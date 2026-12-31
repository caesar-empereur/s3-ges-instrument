# 量产固件版本库

在 firmware-prod 下双击 build.cmd。编译、加密、打包与归档全部成功后，打开 releases/当前版本.txt 核对内部版本和客户包文件名。内部版本由构建号前 12 位与整片镜像 SHA256 前 12 位组成，完整校验值在版本登记表中。

## 2.1 英寸 AMOLED 固件命名

- 内部明文整片镜像为 private/esp32s3-21-amoled-ges-plain.bin，禁止外发。
- 首次量产与客户升级共用 customer/updater/esp32s3-21-amoled-ges-enc.bin。客户 ZIP 使用相同的型号和加密标识，并附版本与工具摘要。
- 旧版归档及 ZIP 保持原名。首次切换到新命名时请一并更新客户工具。文件名用于区分型号，不能替代硬件和密钥批次核对。

## 新板首次烧录

仍使用 firmware-prod/factory.cmd 或 factory_batch.cmd。程序将当前量产构建与本机密钥重新组合，和 firmware-prod/customer/updater/esp32s3-21-amoled-ges-enc.bin 校验一致后再进行设备操作。releases/factory 中保存相同的 16 MiB 镜像副本，仅作内部留档。不要用历史副本覆盖在用文件，也不要将首次烧录脚本、密钥或整个版本库外发。

## 已加密设备升级

只分发当前版本.txt 指定且测试通过的 releases/customer 下的 ZIP。客户解压后在 updater 内运行 update-firmware.bat。整片更新会清空设置、配对及标定。客户包只包含固件、四个 BAT 和说明文档。工具内容变化时单独保留新版 ZIP。

## 登记与核对

- 版本登记.csv 自动生成，每个客户包一行。仅历史镜像表示从 private/archive 补录，没有为旧包匹配或推测升级工具。源文件时间不是发布日期。相同镜像合并记录来源，历史包仅通过格式及摘要校验，未确认适合当前设备。
- 发版记录.csv 由人工维护，每次决定发版时追加一行，记录内部版本、对外版本号、日期、改动、测试结果、生产批次和包名。首次预填当前标识与包名，不代表已经发布。自动登记不会覆盖此表。
- 双击 firmware-prod/register.cmd 可离线复核量产镜像并重建索引。若文件被 Excel 占用，请关闭后重试。登记失败时暂停发包。当前版本指最近成功登记的包，不代表已烧入某台设备。
- 量产镜像的引导程序、分区表和应用已加密，资源和 NVS 未加密。版本库不保存密钥、明文镜像及 ELF。历史原始备份保留在 private/archive。
