# 离线地图模块说明

这个目录放的是 ESP32-P4 离线地图界面的代码、MapTiler 样式文件，以及把电脑上的地图瓦片转换成开发板可快速读取格式的工具脚本。

当前地图界面是第 7 个 GFX 页面，也就是 `ges_show_type = 7`。

## 当前实现

- 从 microSD 卡读取离线地图瓦片。
- 使用 GPS 坐标作为地图中心。
- 没有 GPS 坐标时，显示“当前未获取 gps 坐标 / No GPS position”。
- 右侧有三个按钮：放大、缩小、回到当前位置。
- 地图支持全屏长按拖动平移。
- 从屏幕左右边缘滑动可以切换到其他界面。
- 从屏幕底部上滑可以进入配置界面。
- 当前优先读取 RGB565 原始瓦片，路径为：

```text
/sdcard/map/rgb565/{z}/{x}/{y}.bin
```

当前代码里 JPG fallback 是关闭的：

```cpp
static constexpr bool MAP_USE_RGB565_TILES = true;
static constexpr bool MAP_ALLOW_JPG_FALLBACK = false;
```

所以实际给开发板使用时，建议 SD 卡里准备好 RGB565 `.bin` 瓦片。

## SD 卡接线

当前开发板 SDMMC 引脚来自 ESP32-P4 SD 卡 demo：

| 信号 | GPIO |
|---|---|
| CLK | GPIO43 |
| CMD | GPIO44 |
| D0 | GPIO39 |
| D1 | GPIO40 |
| D2 | GPIO41 |
| D3 | GPIO42 |

挂载路径：

```text
/sdcard
```

建议 SD 卡格式使用 FAT32。exFAT/NTFS 不建议作为当前固件默认格式。

## SD 卡目录结构

电脑上 SD 卡如果是 `F:` 盘，最终建议目录是：

```text
F:\map\rgb565\0\0\0.bin
F:\map\rgb565\1\x\y.bin
F:\map\rgb565\2\x\y.bin
...
```

插到开发板之后，对应路径就是：

```text
/sdcard/map/rgb565/0/0/0.bin
/sdcard/map/rgb565/1/x/y.bin
/sdcard/map/rgb565/2/x/y.bin
...
```

每一张 RGB565 瓦片固定大小：

```text
256 * 256 * 2 = 131072 bytes
```

也就是每张瓦片 128KB。

## 地图瓦片是什么

瓦片就是把整张地图切成很多张 `256x256` 的小图片。

XYZ 瓦片目录格式是：

```text
{z}/{x}/{y}
```

- `z`：缩放级别，数字越大越详细。
- `x`：横向瓦片编号。
- `y`：纵向瓦片编号。

例如：

```text
F:\map\tiles\9\421\212.jpg
F:\map\rgb565\9\421\212.bin
```

这两张代表同一个地图位置，只是格式不同。

## 缩放级别建议

大概可以这样理解：

| 缩放级别 | 适合查看 |
|---|---|
| z0-z5 | 世界、国家范围 |
| z6-z8 | 省、市大概位置 |
| z9-z10 | 城市范围 |
| z11-z12 | 区县、主干路 |
| z13 | 街区、大路网 |
| z14 | 开始能看普通街道 |
| z15-z16 | 街道级比较实用，骑行/户外导航更舒服 |
| z17+ | 楼栋、小路、非常细节 |

当前代码最大缩放级别是：

```cpp
#define MAP_UI_MAX_ZOOM 9
```

如果 SD 卡已经准备了更高 zoom，比如 z12、z14，需要同步修改 `components/lib/map/map-ui.h` 里的 `MAP_UI_MAX_ZOOM`，否则界面最多只能缩放到 z9。

## 容量估算

RGB565 原始瓦片不会压缩，每张固定 128KB，所以容量增长很快。缩放级别每增加 1 级，瓦片数量大约变成 4 倍。

粗略建议：

- 全中国 z0-z9：适合快速验证，容量压力小。
- 全中国 z0-z12：可以作为全国概览和城市级地图，容量会明显增加。
- 全中国 z0-z14：RGB565 格式可能非常大，不建议直接全量放进 64GB 卡。
- z15-z16：建议只做重点城市、骑行路线、户外区域，不建议全中国全量生成。

实际产品方案建议：

```text
全国：z0-z12
重点区域：z13-z16
```

这样 64GB 卡更合理。



## JPG 转 baseline JPEG

如果以后打开 JPG fallback，LVGL/TJPGD 通常只支持 baseline JPEG，不支持 progressive JPEG。MapTiler Server 有时导出 progressive JPEG，所以可以先执行：

```powershell
powershell -ExecutionPolicy Bypass -File components/lib/map/tools/convert-jpg-to-baseline.ps1 -Path F:\map\tiles -OnlyProgressive
```

说明：

- 这个脚本会扫描 `F:\map\tiles` 下所有 `.jpg`。
- `-OnlyProgressive` 表示只转换 progressive JPEG。
- 当前固件主要用 RGB565，所以这一步不是必须，但保留给 JPG fallback 使用。

## JPG 瓦片转 RGB565

这是当前最重要的一步。开发板实际显示建议使用 RGB565 `.bin`，这样不用在 ESP32 上解 JPG，地图拖动会流畅很多。

转换命令：

powershell -ExecutionPolicy Bypass -File components/lib/map/tools/convert-image-tiles-to-rgb565.ps1 -Source D:\map\qgis\raster-png\quanguo-7 -Out D:\map\bin\quanguo-7

转换后的目录：

```text
F:\map\rgb565\{z}\{x}\{y}.bin
```

插回开发板后，对应：

```text
/sdcard/map/rgb565/{z}/{x}/{y}.bin
```



4. 转成 RGB565：

```powershell
powershell -ExecutionPolicy Bypass -File components/lib/map/tools/convert-jpg-tiles-to-rgb565.ps1 -Source F:\map\tiles -Out F:\map\rgb565


```

5. 确认 SD 卡里存在：

```text
F:\map\rgb565\0\0\0.bin
F:\map\rgb565\...\...\....bin
```

6. 弹出 SD 卡，插回开发板。
7. 烧录固件，左右滑到地图界面测试。

## 户外地图和卫星地图

当前 `outdoor-lite.style.json` 是基于 OSM 数据的户外风格样式，但是否能显示等高线、山体阴影、山川河流，取决于源数据里有没有这些图层。

可以使用的方向：

- 普通 OSM 地图：道路、城市、河流、地名。
- 户外/Topo 地图：更适合骑行、徒步，通常包含等高线、山体阴影、水系、绿地。
- 卫星地图：显示真实影像，但容量会比普通地图更大，尤其是 z14 以上。

不管源头是普通地图、户外地图还是卫星地图，只要最后转换成下面这种目录，当前固件就能读：

```text
/sdcard/map/rgb565/{z}/{x}/{y}.bin
```

## 当前固件相关文件

| 文件 | 作用 |
|---|---|
| `map-ui.cpp` | 地图界面、瓦片显示、缩放、拖动、GPS 定位 |
| `map-ui.h` | 地图 UI 对外接口 |
| `map-sd.cpp` | SD 卡挂载 |
| `map-sd.h` | SD 卡接口 |
| `outdoor-lite.style.json` | MapTiler 本地地图样式 |
| `tools/export-maptiler-raster.mjs` | 从 MapTiler Server 导出 JPG 瓦片 |
| `tools/convert-jpg-to-baseline.ps1` | JPG 转 baseline JPEG |
| `tools/convert-jpg-tiles-to-rgb565.ps1` | JPG 瓦片转 RGB565 `.bin` |

## 当前代码参数

当前几个重要参数在 `map-ui.h`：

```cpp
#define MAP_UI_MAX_ZOOM 9
#define MAP_UI_USE_RGB565_TILES 1
#define MAP_UI_ALLOW_JPG_FALLBACK 0
#define MAP_UI_TILE_MEMORY_CACHE_COUNT 64
```

说明：

- `MAP_UI_MAX_ZOOM`：界面允许缩放到的最大级别。
- `MAP_UI_USE_RGB565_TILES`：优先读取 RGB565 `.bin`。
- `MAP_UI_ALLOW_JPG_FALLBACK`：是否允许找不到 `.bin` 时读取 JPG。
- `MAP_UI_TILE_MEMORY_CACHE_COUNT`：内存缓存瓦片数量，64 张大约占 8MB PSRAM。

如果 SD 卡准备了 z12，但是 `MAP_UI_MAX_ZOOM` 还是 9，界面仍然只能到 z9。
