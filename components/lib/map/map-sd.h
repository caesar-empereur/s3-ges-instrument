#ifndef MAP_SD_H
#define MAP_SD_H

#include "esp_err.h"
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define MAP_SD_MOUNT_POINT "/sdcard"
#define MAP_SD_MAP_ROOT MAP_SD_MOUNT_POINT "/map"
#define MAP_SD_RGB565_ROOT MAP_SD_MAP_ROOT "/quanguo"
// #define MAP_SD_RGB565_ROOT MAP_SD_MAP_ROOT "/guangdong-normal-13"
#define MAP_SD_TILES_ROOT MAP_SD_MAP_ROOT "/tiles"
#define MAP_SD_TEST_TILE_PATH MAP_SD_RGB565_ROOT "/0/0/0.bin"
#define MAP_SD_RGB565_TILE_PATH_FORMAT MAP_SD_RGB565_ROOT "/%u/%ld/%ld.bin"
#define MAP_SD_JPG_TILE_PATH_FORMAT MAP_SD_TILES_ROOT "/%u/%ld/%ld.jpg"
#define MAP_SD_PNG_TILE_PATH_FORMAT MAP_SD_TILES_ROOT "/%u/%ld/%ld.png"
#define MAP_SD_TILE_PATH_MAX 128
#define MAP_SD_LVGL_TILE_PATH_MAX (MAP_SD_TILE_PATH_MAX + 2)

esp_err_t map_sd_mount_once(void);
bool map_sd_is_mounted(void);
const char * map_sd_last_error(void);
typedef struct {
    char filesystem[12];
    uint64_t total_bytes;
    uint64_t used_bytes;
    uint64_t free_bytes;
} map_sd_info_t;
/* May scan the FAT to count free clusters; call from an I/O worker, not LVGL. */
esp_err_t map_sd_get_info(map_sd_info_t * info);

#ifdef __cplusplus
}
#endif

#endif
