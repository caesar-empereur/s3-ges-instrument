# ESP32-S3 生产与发版

量产构建成功后自动归档到 [releases](releases/)。查看 [版本登记与客户发包说明](RELEASES.md)。双击 register.cmd 可离线补登当前版本和历史镜像，不连接设备。

## 查看运行日志

售后单独发 **customer/updater/export-fault-log.bat** 即可。客户收到后双击「export-fault-log.bat」，将生成的 TXT 发回。该工具需要支持 S3DIAG? 的固件，不能读取旧固件的历史故障。请在整片更新前导出。每次发版应在内部按构建号留存匹配的 ELF，用于解析 pc 和 bt 地址，勿将 ELF 发给客户。

客户版 **customer/updater/monitor.bat** 可独立运行，只显示选定的应用日志。更新成功后也会自动进入相同的监视界面，按 Q 退出。脚本由 bundle.py 从更新工具的共享代码生成。内部排查请使用下方的 monitor.cmd。

连接仪表原生 USB 口，关闭占用串口的软件，双击 **monitor.cmd**。只有一块仪表时直接打开 IDF Monitor，多块时选择编号。启动不复位，不依赖本地 ELF，不解析崩溃地址。按 Ctrl+] 退出后再更新。QMI 日志中 axis=2 是默认安装轴，rot 是屏幕角度，r 和 p 是横滚和俯仰（度）。旧固件可能不显示 rot。

## 双击操作

1. 修改程序或资源后，双击 **build.cmd**。无需连接板子。看到“编译和加密完成”后，从 customer/updater 取文件。失败时不要下发旧文件。
2. 每块新板首次使用时，接好原生 USB 数据线，关闭串口监视器，双击 **factory.cmd**。输入端口（如 `COM47`）或列表编号（如 `1`、`2`）选择设备。核对目标后，再输入该设备的端口或编号确认整片写入。端口不区分大小写。校验通过后按提示输入 **BURN**，永久写入密钥和安全位。保持供电直到看到启动检查结果。
3. 已经加密的板子使用 USB 更新工具，后续不用再烧密钥。每次整片更新均会清空设置、配对和标定。

4. 烧录后若提示串口拒绝访问或验证未完成，请关闭串口监视器，双击 **verify.cmd** 选择原板。它会重启并读取安全状态，核对启动版本和资源，不写入 Flash 或 eFuse。核对依据是当前 customer/updater/esp32s3-21-amoled-ges-enc.bin，请勿先替换固件或重复首次烧录。

在设备选择界面按 R 再回车可重新检测。选择设备或确认写入时直接回车可取消。开始整片写入后不要中途退出。两个窗口都会停留显示结果。

**只向客户发送 [customer/updater](customer/updater/) 中的发布文件。** 2.1 英寸 AMOLED 版本改名后，首次请提供完整新版 updater 文件夹，以后可单独替换 esp32s3-21-amoled-ges-enc.bin。不要发送日志、生产脚本、密钥或工程。

## 批量操作

使用独立供电的数据 HUB，关闭串口监视器，断开不参与的设备。先核对列表中的端口和 USB 序列号。列表显示候选设备，开始后才逐台检查芯片，不会自动加入新插入的设备。R 刷新，空回车取消。一次确认后不再逐台询问。

- 新板用 **factory_batch.cmd**。输入 `BURN ALL` 确认全部，或 `BURN 1,3,COM48` 指定设备。每组最多 10 台，每台独立预检、写入并校验整片，随后永久烧入密钥和安全位，再验证启动。已加密或预检失败的板子不会写入。结果在 private/batches 下。若安全位写入异常，请单独运行 verify.cmd 核验，勿直接重烧。
- 已加密仪表用 **customer/updater/update-batch.bat**。输入 `UPDATE ALL` 或 `UPDATE 1,3,COM48`。最多同时更新 10 台，剩余自动排队。只连接同一密钥批次的兼容机型，工具无法读取密钥来判断批次。整片更新清空设置、配对、标定及故障记录。结果日志位于 Windows 临时目录，结束时显示路径。
- 先用少量样板验证供电、启动和资源，再扩大并发数量。操作期间不要执行 build.cmd、拔线或关闭窗口。等待所有结果，再处理失败设备。

| 目录 | 用途 |
|---|---|
| customer/updater | 加密固件、四个客户脚本及英文说明 |
| private | 工厂留存的明文镜像 esp32s3-21-amoled-ges-plain.bin，禁止直接烧录或外发 |
| keys | 只使用 flash.key。retired 归档已停用的签名文件 |
| config | 量产配置 sdkconfig.release、本机构建配置和密钥指纹 |
| scripts | 加密打包、首次烧录及虚拟芯片测试源码 |
| [updater](updater/README.md) | BAT 更新工具源码，双击或拖入 BIN，支持输入设备编号或 COM 端口 |

## 密钥和环境

先离线备份 **firmware-prod/keys/flash.key**。这是本批次唯一使用的 32 字节 XTS-AES-128 密钥，换电脑时恢复原文件并限制目录访问权限。Git 忽略 keys、private、customer 和 build，克隆仓库不会恢复密钥。config/flash.sha256 用于核对密钥。仅全新产品线且没有原密钥和指纹时才运行 `python firmware-prod/scripts/keys.py`。

本机使用 ESP-IDF 5.5.3、esptool 4.12.0 和 16 MiB 原生 USB Serial/JTAG 仪表。不要使用普通 VS Code Flash 或明文镜像烧录量产板。

## 编译缓存和源码

VS Code 和量产脚本都读取工程根目录的同一份源码。改完代码并保存后，直接双击 **build.cmd** 即可，不需要先在 VS Code 中编译，也不用复制文件或创建软链接。

- 日常开发使用根目录的 `sdkconfig` 和 `build/`，保持明文开发配置。
- 量产使用 `firmware-prod/config/sdkconfig.release` 和独立的本机配置，增量编译到根目录的 `build/prod/`。脚本从这里读取量产版引导程序、分区表、应用和资源，按地址加密打包。不能用 VS Code 的开发版产物替代。
- Git 忽略整个根目录 `build/`。清理它也会清除量产缓存。**factory.cmd** 需要这份缓存核对密钥和客户镜像，清理后请先重新运行 **build.cmd**，这会根据当前源码重新生成客户包。已发版的镜像请另行归档。

## 固件布局
- 0x0 引导程序、0x10000 分区表、0x20000 factory 程序按各自地址做硬件 XTS 加密。0x11000 的 NVS 保持未加密、初始全 FF。0x17000 空洞保存版本和 SHA-256 校验值。0xBA0000 的图片、语音为明文。编译进程序的字体、图标等常量随程序加密。
- 所有更新均覆盖 16 MiB，包括设置、配对和标定。无 B 槽。断电后用同一份密文从头重刷。NVS 未加密意味着持有 Flash 的人可读取其中的配置和凭据。

## 快速烧录

新板使用 RAM Stub 压缩传输，写完重新进入 ROM 并核对同一台设备的 MAC 和整片 MD5，再允许写 eFuse。已加密板通过安全下载模式写入，不能运行 Stub。两条路径都按 4 KiB 扇区区分数据和全 FF 空白区。空白区只擦除，仍然重置整片。窗口显示实际传输量及耗时。

客户首次解压 updater 后双击「update-firmware.bat」，也可将 BIN 拖到 BAT 上。只需 BAT 和 BIN，使用 Windows 自带的 Windows PowerShell 5.1 和 .NET Framework。发布时同步更新 customer/updater 中的脚本与说明。只重打客户工具包可在 IDF 终端运行 `python firmware-prod/scripts/bundle.py`，客户电脑无需 Python。可使用 `update-firmware.bat --check` 离线核对镜像。

## 新板首次烧录

先用一台可报废样板测试。首次烧录永久修改芯片。操作前备份 flash.key，关闭串口监视器，连接稳定电源并核对目标端口。
脚本检查芯片、容量、密钥槽和安全状态。通过端口或编号确认后，脚本自动核对 USB 序列号，再整片写入密文。ROM 校验通过后再输入 BURN，批量写入 BLOCK_KEY0 和安全位。烧入后密钥不可读写，SPI_BOOT_CRYPT_CNT 固定为 7，禁用 JTAG、直接启动、下载缓存和手动加密，锁定缓存保护位，保留 ROM 安全下载。eFuse 操作不可逆。若烧录过程异常，请停止并检查芯片状态，勿强制重烧。

出货前验证断电冷启动、设置保存、图片、声音、原生 USB 重连，并实际用更新站再刷另一版本。必须验证整片更新后设置重置。安全下载不支持普通回读，更新工具通过 SHA-256 校验、传输应答和应用启动回报检查结果。没有实板验证前不要批量生产。

所有板共用同一密钥，泄露影响全批，板间可复制密文。SHA-256 只能检测文件损坏，不能认证发布者。未启用签名、Secure Boot 或防降级。不同密钥批次不可混刷。参考 [乐鑫 Flash 加密](https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/security/flash-encryption.html) 和 [外部启用流程](https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/security/security-features-enablement-workflows.html)。
