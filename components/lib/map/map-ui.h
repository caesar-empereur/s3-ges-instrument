#ifndef MAP_UI_H
#define MAP_UI_H

#include "../gps/gpsdata.h"
#include <lvgl.h>
#include <stdint.h>

/*
 * 地图缩放级别配置。
 * SD 卡里如果只准备了 z0-z9，就保持最大缩放为 9。
 * 如果已经准备了 z0-z12 或更高，需要把 MAP_UI_MAX_ZOOM 同步改大。
 */
#define MAP_UI_MIN_ZOOM 0

#define MAP_UI_MAX_ZOOM 17

#define MAP_UI_DEFAULT_ZOOM 5

/*
 * 没有 GPS 坐标、也没有手动移动地图时使用的默认中心点。
 * 当前默认放在深圳，适合只放广东省离线瓦片时室内无 GPS 的场景。
 */
#define MAP_UI_DEFAULT_LAT 22.54310

#define MAP_UI_DEFAULT_LON 114.05790

/*
 * 地图瓦片读取格式配置。
 * 推荐保持 MAP_UI_USE_RGB565_TILES = 1，开发板直接读取 RGB565 .bin，速度最快。
 * 如果要在找不到 .bin 时尝试读取 JPG，需要打开 MAP_UI_ALLOW_JPG_FALLBACK。
 */
#define MAP_UI_USE_RGB565_TILES 1

#define MAP_UI_ALLOW_JPG_FALLBACK 0

/*
 * 每次刷新最多启动多少个 SD 瓦片加载请求。
 * 数值越大，首次补图更快，但单次刷新压力也更大。
 */
#define MAP_UI_TILE_LOADS_PER_DRAW 2

/*
 * 找不到的瓦片会记进一个小缓存，避免反复访问不存在的文件。
 */
#define MAP_UI_MISSING_TILE_CACHE_COUNT 24

/*
 * 后台瓦片加载队列长度。
 */
#define MAP_UI_TILE_LOAD_QUEUE_LENGTH 4

/*
 * RGB565 瓦片内存缓存数量。
 * 每张 256x256 RGB565 瓦片占 128KB。
 * 64 张约占 8MB PSRAM。
 */
#define MAP_UI_TILE_MEMORY_CACHE_COUNT 12

#ifdef __cplusplus
extern "C" {
#endif

void map_ui_draw_at(gps_data_t gps_data, int32_t x, int32_t y);
void map_ui_draw_embedded_at(gps_data_t gps_data, lv_obj_t * parent, int32_t x, int32_t y);
void map_ui_set_heading(int16_t heading);
void map_ui_set_zoom(uint8_t zoom);
void map_ui_pan_by_pixels(int32_t dx, int32_t dy);
void map_ui_zoom_in(void);
void map_ui_zoom_out(void);
void map_ui_center_on_gps(void);
void map_ui_set_control_active(uint8_t control);
bool map_ui_has_pending_redraw(void);
bool map_ui_has_urgent_redraw(void);
void map_ui_finish_interaction(void);

#ifdef __cplusplus
}
#endif

#endif
