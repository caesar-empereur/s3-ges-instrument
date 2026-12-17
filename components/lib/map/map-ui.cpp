#include "map-ui.h"
#include "map-ui-config.h"
#include "map-sd.h"
#include "osm-tiles.h"
#include "../refresh/refresh-data.h"

#include "../font/app-font.h"
#include "../i18n/i18n.h"

#include "esp_log.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/idf_additions.h"
#include <atomic>
#include "freertos/task.h"
#include <lvgl.h>
#include "misc/cache/instance/lv_image_cache.h"

#include <math.h>
#include <dirent.h>
#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

static const char * TAG = "map_ui";

static constexpr int32_t TILE_SIZE = 256;
static constexpr int32_t TILE_BYTES_RGB565 = TILE_SIZE * TILE_SIZE * 2;
static constexpr double MAP_PI = 3.14159265358979323846;
static constexpr float MAP_DEG_TO_RAD = 0.01745329251994329577f;
static constexpr int32_t MAP_GPS_MARKER_SIZE = 64;
static constexpr int32_t MAP_GPS_MARKER_HALF = MAP_GPS_MARKER_SIZE / 2;

static lv_obj_t * s_screen;
static lv_obj_t * s_root;
static lv_obj_t * s_canvas;
static lv_obj_t * s_tile_img[9];
static lv_obj_t * s_gps_marker;
static lv_obj_t * s_title_label;
static lv_obj_t * s_status_label;
static lv_obj_t * s_position_label;
static lv_obj_t * s_control_btn[10];
static lv_image_dsc_t s_tile_dsc[9];
static uint8_t * s_tile_rgb565[9];
static char s_tile_paths[9][MAP_SD_LVGL_TILE_PATH_MAX];
static char s_tile_keys[9][28];
static char s_tile_source[9];
static std::atomic<uint8_t> s_tile_load_state[9]{};
static bool s_tile_load_result[9];
static char s_tile_load_keys[9][28];
static uint8_t * s_tile_cache_rgb565[MAP_UI_TILE_MEMORY_CACHE_COUNT];
static char s_tile_cache_keys[MAP_UI_TILE_MEMORY_CACHE_COUNT][28];
static uint32_t s_tile_cache_used[MAP_UI_TILE_MEMORY_CACHE_COUNT];
static uint32_t s_tile_cache_clock;
static char s_missing_tile_keys[MAP_UI_MISSING_TILE_CACHE_COUNT][28];
static int32_t s_missing_tile_next;
static QueueHandle_t s_tile_load_queue;
static TaskHandle_t s_tile_load_task;
static uint8_t s_zoom = MAP_UI_DEFAULT_ZOOM;
static int32_t s_canvas_x;
static int32_t s_canvas_y;
static int32_t s_last_center_x = INT32_MIN;
static int32_t s_last_center_y = INT32_MIN;
static bool s_last_mounted;
static bool s_center_initialized;
static bool s_follow_gps = true;
static bool s_user_panned_map;
static double s_center_lat = MAP_UI_DEFAULT_LAT;
static double s_center_lon = MAP_UI_DEFAULT_LON;
static gps_data_t s_last_gps_data;
static bool s_has_last_gps_data;
static bool s_pending_redraw;
static uint32_t s_last_motion;
static bool s_was_online;
static char s_osm_failed[9][28];
static int s_failure_idx;
static bool s_from_disk;
static uint32_t s_next_fetch;
static bool s_urgent_redraw;
static bool s_embedded_draw;
static uint8_t s_active_control;
static int16_t s_heading_deg;
static bool s_has_heading;
static TickType_t s_last_marker_log_tick;
static char s_status_override[64];
static TickType_t s_status_override_until;

typedef struct {
    float x;
    float y;
} MapPoint;

static bool gps_has_valid_position(gps_data_t gps_data)
{
    return gps_data.fix_valid &&
           gps_data.latitude >= 3.0f && gps_data.latitude <= 55.0f &&
           gps_data.longitude >= 70.0f && gps_data.longitude <= 140.0f;
}

static double clamp_double(double value, double min_value, double max_value)
{
    if(value < min_value) {
        return min_value;
    }
    if(value > max_value) {
        return max_value;
    }
    return value;
}

static double lon_to_tile_x(double lon, uint8_t zoom)
{
    double n = (double)(1U << zoom);
    return (lon + 180.0) / 360.0 * n;
}

static double lat_to_tile_y(double lat, uint8_t zoom)
{
    double lat_rad = lat * MAP_PI / 180.0;
    double n = (double)(1U << zoom);
    return (1.0 - log(tan(lat_rad) + 1.0 / cos(lat_rad)) / MAP_PI) / 2.0 * n;
}

static double tile_x_to_lon(double tile_x, uint8_t zoom)
{
    double n = (double)(1U << zoom);
    return tile_x / n * 360.0 - 180.0;
}

static double tile_y_to_lat(double tile_y, uint8_t zoom)
{
    double n = (double)(1U << zoom);
    double lat_rad = atan(sinh(MAP_PI * (1.0 - 2.0 * tile_y / n)));
    return lat_rad * 180.0 / MAP_PI;
}

static int16_t normalize_heading(int16_t heading)
{
    int32_t value = heading % 360;
    return value < 0 ? value + 360 : value;
}

static lv_point_precise_t precise_point(float x, float y)
{
    return (lv_point_precise_t) {.x = x, .y = y};
}

static MapPoint rotate_marker_point(float x, float y, float heading_deg)
{
    float angle = heading_deg * MAP_DEG_TO_RAD;
    float sin_a = sinf(angle);
    float cos_a = cosf(angle);
    return (MapPoint) {
        .x = x * cos_a - y * sin_a,
        .y = x * sin_a + y * cos_a,
    };
}

static void set_center_from_tile(double tile_x, double tile_y, uint8_t zoom)
{
    int32_t max_tile = (1 << zoom) - 1;
    tile_x = clamp_double(tile_x, 0.0, (double)max_tile + 0.999);
    tile_y = clamp_double(tile_y, 0.0, (double)max_tile + 0.999);
    s_center_lon = tile_x_to_lon(tile_x, zoom);
    s_center_lat = tile_y_to_lat(tile_y, zoom);
    s_center_initialized = true;
}

static bool file_exists(const char * path)
{
    struct stat st;
    return stat(path, &st) == 0 && st.st_size > 0;
}

static void clear_missing_tile_cache(void)
{
    memset(s_missing_tile_keys, 0, sizeof(s_missing_tile_keys));
    s_missing_tile_next = 0;
}

static void set_status_override(const char * text)
{
    snprintf(s_status_override, sizeof(s_status_override), "%s", text);
    s_status_override_until = xTaskGetTickCount() + pdMS_TO_TICKS(1800);
}

static bool status_override_active(void)
{
    return s_status_override[0] != '\0' &&
           (int32_t)(s_status_override_until - xTaskGetTickCount()) > 0;
}

enum TileLoadState : uint8_t {
    TILE_LOAD_IDLE = 0,
    TILE_LOAD_QUEUED = 1,
    TILE_LOAD_LOADING = 2,
    TILE_LOAD_DONE = 3,
};

struct TileLoadRequest {
    int32_t idx;
    char key[28];
    char path[MAP_SD_TILE_PATH_MAX];
    bool check_osm;
};

static bool ensure_tile_buffer(int32_t idx)
{
    if(s_tile_rgb565[idx] != NULL) {
        return true;
    }

    s_tile_rgb565[idx] = (uint8_t *)heap_caps_malloc(
        TILE_BYTES_RGB565, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if(s_tile_rgb565[idx] == NULL) {
        s_tile_rgb565[idx] = (uint8_t *)heap_caps_malloc(TILE_BYTES_RGB565, MALLOC_CAP_8BIT);
    }
    if(s_tile_rgb565[idx] == NULL) {
        ESP_LOGE(TAG, "Failed to allocate RGB565 tile buffer idx=%ld", (long)idx);
        return false;
    }
    return true;
}

static bool read_rgb565_tile_into_buffer(const char * path, int32_t idx)
{
    if(!ensure_tile_buffer(idx)) {
        return false;
    }

    FILE * file = fopen(path, "rb");
    if(file == NULL) {
        ESP_LOGW(TAG, "Open RGB565 tile failed path=%s", path);
        return false;
    }

    size_t bytes_read = fread(s_tile_rgb565[idx], 1, TILE_BYTES_RGB565, file);
    fclose(file);

    if(bytes_read != TILE_BYTES_RGB565) {
        ESP_LOGW(TAG, "Bad RGB565 tile size idx=%ld path=%s read=%lu",
                 (long)idx, path, (unsigned long)bytes_read);
        return false;
    }
    return true;
}

static void prepare_rgb565_tile_dsc(int32_t idx)
{
    s_tile_dsc[idx] = {};
    s_tile_dsc[idx].header.magic = LV_IMAGE_HEADER_MAGIC;
    s_tile_dsc[idx].header.cf = LV_COLOR_FORMAT_RGB565;
    s_tile_dsc[idx].header.flags = 0;
    s_tile_dsc[idx].header.w = TILE_SIZE;
    s_tile_dsc[idx].header.h = TILE_SIZE;
    s_tile_dsc[idx].header.stride = TILE_SIZE * 2;
    s_tile_dsc[idx].data_size = TILE_BYTES_RGB565;
    s_tile_dsc[idx].data = s_tile_rgb565[idx];
}

static bool ensure_tile_cache_buffer(int32_t idx)
{
    if(s_tile_cache_rgb565[idx] != NULL) {
        return true;
    }

    s_tile_cache_rgb565[idx] = (uint8_t *)heap_caps_malloc(
        TILE_BYTES_RGB565, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if(s_tile_cache_rgb565[idx] == NULL) {
        s_tile_cache_rgb565[idx] = (uint8_t *)heap_caps_malloc(
            TILE_BYTES_RGB565, MALLOC_CAP_8BIT);
    }
    if(s_tile_cache_rgb565[idx] == NULL) {
        ESP_LOGW(TAG, "Failed to allocate tile cache buffer idx=%ld", (long)idx);
        return false;
    }
    return true;
}

static bool key_is_visible_tile(const char * key)
{
    if(key == NULL || key[0] == '\0') {
        return false;
    }

    for(int32_t i = 0; i < 9; i++) {
        if(s_tile_keys[i][0] != '\0' && strcmp(s_tile_keys[i], key) == 0) {
            return true;
        }
    }
    return false;
}

static int32_t find_cached_tile(const char * key)
{
    if(key == NULL || key[0] == '\0') {
        return -1;
    }

    for(int32_t i = 0; i < MAP_UI_TILE_MEMORY_CACHE_COUNT; i++) {
        if(s_tile_cache_keys[i][0] != '\0' &&
           strcmp(s_tile_cache_keys[i], key) == 0 &&
           s_tile_cache_rgb565[i] != NULL) {
            s_tile_cache_used[i] = ++s_tile_cache_clock;
            return i;
        }
    }
    return -1;
}

static int32_t find_tile_cache_victim(void)
{
    for(int32_t i = 0; i < MAP_UI_TILE_MEMORY_CACHE_COUNT; i++) {
        if(s_tile_cache_keys[i][0] == '\0') {
            return i;
        }
    }

    int32_t victim = -1;
    uint32_t oldest = UINT32_MAX;
    for(int32_t i = 0; i < MAP_UI_TILE_MEMORY_CACHE_COUNT; i++) {
        if(key_is_visible_tile(s_tile_cache_keys[i])) {
            continue;
        }
        if(s_tile_cache_used[i] < oldest) {
            oldest = s_tile_cache_used[i];
            victim = i;
        }
    }

    if(victim >= 0) {
        return victim;
    }

    oldest = UINT32_MAX;
    for(int32_t i = 0; i < MAP_UI_TILE_MEMORY_CACHE_COUNT; i++) {
        if(s_tile_cache_used[i] < oldest) {
            oldest = s_tile_cache_used[i];
            victim = i;
        }
    }
    return victim;
}

static bool remember_tile_cache_from_slot(int32_t slot_idx, const char * key)
{
    if(slot_idx < 0 || slot_idx >= 9 || key == NULL || key[0] == '\0' ||
       s_tile_rgb565[slot_idx] == NULL) {
        return false;
    }

    int32_t cache_idx = find_cached_tile(key);
    if(cache_idx < 0) {
        cache_idx = find_tile_cache_victim();
    }
    if(cache_idx < 0 || !ensure_tile_cache_buffer(cache_idx)) {
        return false;
    }

    memcpy(s_tile_cache_rgb565[cache_idx], s_tile_rgb565[slot_idx], TILE_BYTES_RGB565);
    snprintf(s_tile_cache_keys[cache_idx], sizeof(s_tile_cache_keys[cache_idx]), "%s", key);
    s_tile_cache_used[cache_idx] = ++s_tile_cache_clock;
    return true;
}

static bool restore_tile_cache_to_slot(int32_t cache_idx, int32_t slot_idx, const char * key)
{
    if(cache_idx < 0 || cache_idx >= MAP_UI_TILE_MEMORY_CACHE_COUNT ||
       slot_idx < 0 || slot_idx >= 9 ||
       s_tile_cache_rgb565[cache_idx] == NULL ||
       !ensure_tile_buffer(slot_idx)) {
        return false;
    }

    memcpy(s_tile_rgb565[slot_idx], s_tile_cache_rgb565[cache_idx], TILE_BYTES_RGB565);
    prepare_rgb565_tile_dsc(slot_idx);
    lv_image_cache_drop(&s_tile_dsc[slot_idx]);
    lv_image_set_src(s_tile_img[slot_idx], &s_tile_dsc[slot_idx]);
    snprintf(s_tile_keys[slot_idx], sizeof(s_tile_keys[slot_idx]), "%s", key);
    s_tile_source[slot_idx] = 'R';
    s_tile_load_state[slot_idx] = TILE_LOAD_IDLE;
    s_tile_cache_used[cache_idx] = ++s_tile_cache_clock;
    lv_obj_remove_flag(s_tile_img[slot_idx], LV_OBJ_FLAG_HIDDEN);
    return true;
}

// Only the SD task owns these source buffers. A 3x3 viewport intersects
// at most four parents at z-1. Never save an enlarged preview as a real tile.
struct ParentTile {
    int z=-1,x=0,y=0;
    uint16_t *pixels=nullptr;
};
static const uint16_t *parent_pixels(int z,int x,int y){
    static ParentTile parents[4];
    static unsigned next;
    for(auto &p:parents)
        if(p.z==z && p.x==x && p.y==y) return p.pixels;
    char path[MAP_SD_TILE_PATH_MAX];
    snprintf(path,sizeof path,MAP_SD_RGB565_TILE_PATH_FORMAT,(unsigned)z,(long)x,(long)y);
    FILE *file=fopen(path,"rb");
    if(!file) return nullptr;
    auto &p=parents[next++%4];
    p.z=-1;
    if(!p.pixels) p.pixels=(uint16_t*)heap_caps_malloc(TILE_BYTES_RGB565,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    bool ok=p.pixels && fread(p.pixels,1,TILE_BYTES_RGB565,file)==TILE_BYTES_RGB565;
    fclose(file);
    if(!ok) return nullptr;
    p.z=z;p.x=x;p.y=y;
    return p.pixels;
}
static bool make_preview(const TileLoadRequest &request){
    int z,x,y;
    if(sscanf(request.key,"%d/%d/%d",&z,&x,&y)!=3 || !ensure_tile_buffer(request.idx)) return false;
    for(int shift=1;shift<=6 && shift<=z;shift++){
        auto *src=parent_pixels(z-shift,x>>shift,y>>shift);
        if(!src) continue;
        const int scale=1<<shift;
        int sx=(x%scale)*(TILE_SIZE>>shift), sy=(y%scale)*(TILE_SIZE>>shift);
        auto *dst=(uint16_t*)s_tile_rgb565[request.idx];
        for(int row=0;row<TILE_SIZE;row+=scale){
            const auto *line=src+(sy+(row>>shift))*TILE_SIZE+sx;
            for(int col=0;col<TILE_SIZE;col++) dst[col]=line[col>>shift];
            for(int i=1;i<scale;i++) memcpy(dst+i*TILE_SIZE,dst,TILE_SIZE*2);
            dst+=scale*TILE_SIZE;
        }
        ESP_LOGI(TAG,"preview z%d from z%d",z,z-shift);
        return true;
    }
    return false;
}

static void tile_loader_task(void * arg)
{
    (void)arg;
    TileLoadRequest request = {};
    while(true) {
        if(xQueueReceive(s_tile_load_queue, &request, portMAX_DELAY) != pdTRUE) {
            continue;
        }

        if(request.idx == -1) {
            map_sd_mount_once();
            continue;
        }
        if(request.idx < 0 || request.idx >= 9) {
            continue;
        }

        s_tile_load_state[request.idx] = TILE_LOAD_LOADING;
        uint16_t *cached=nullptr;
        bool hit=request.check_osm && osm_cached(request.key,&cached);
        bool ok=false;
        if(hit){
            if(ensure_tile_buffer(request.idx)){
                memcpy(s_tile_rgb565[request.idx],cached,TILE_BYTES_RGB565);
                ok=true;
            }
            free(cached);
            ESP_LOGI(TAG,"OSM disk hit");
        }else ok=read_rgb565_tile_into_buffer(request.path,request.idx);
        bool preview=!ok && make_preview(request);
        ok=ok || preview;
        snprintf(s_tile_load_keys[request.idx], sizeof(s_tile_load_keys[request.idx]),
                 "%s%.26s",hit?"@":preview?"~":"",request.key);
        static bool reported;
        if(ok && !preview && !hit && !reported) {
            ESP_LOGI(TAG,"tile read: %s bytes=%d stack_free=%u",request.path,(int)TILE_BYTES_RGB565,
                     (unsigned)uxTaskGetStackHighWaterMark(nullptr));
            reported=true;
        }
        s_tile_load_result[request.idx] = ok;
        s_tile_load_state[request.idx] = TILE_LOAD_DONE;
    }
}

static void ensure_tile_loader_task(void)
{
    if(s_tile_load_queue == NULL) {
        s_tile_load_queue = xQueueCreateWithCaps(MAP_UI_TILE_LOAD_QUEUE_LENGTH, sizeof(TileLoadRequest), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if(s_tile_load_queue == NULL) {
            ESP_LOGE(TAG, "Failed to create tile load queue");
            return;
        }
    }

    if(s_tile_load_task == NULL) {
        ESP_LOGI(TAG,"loader: largest internal=%u PSRAM free=%u",
                 (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
                 (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
        BaseType_t ret = xTaskCreatePinnedToCoreWithCaps(
            tile_loader_task, "map_tile", 20480, NULL, 3, &s_tile_load_task, 0,
            MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if(ret != pdPASS) {
            ESP_LOGE(TAG, "Failed to create tile loader task");
            s_tile_load_task = NULL;
        }
    }
}

static bool queue_rgb565_tile_load(int32_t idx, const char * key, const char * path)
{
    ensure_tile_loader_task();
    if(s_tile_load_queue == NULL || s_tile_load_task == NULL) {
        return false;
    }

    if(s_tile_load_state[idx] == TILE_LOAD_QUEUED ||
       s_tile_load_state[idx] == TILE_LOAD_LOADING) {
        return true;
    }

    TileLoadRequest request = {};
    request.idx = idx;
    request.check_osm = s_was_online;
    snprintf(request.key, sizeof(request.key), "%s", key);
    snprintf(request.path, sizeof(request.path), "%s", path);
    // Publish before waking the other core so a fast read cannot be
    // overwritten with QUEUED after the worker has already reported DONE.
    s_tile_load_state[idx] = TILE_LOAD_QUEUED;
    if(xQueueSend(s_tile_load_queue, &request, 0) != pdTRUE) {
        s_tile_load_state[idx] = TILE_LOAD_IDLE;
        return false;
    }
    return true;
}

static bool is_missing_tile_key(const char * key)
{
    for(int32_t i = 0; i < MAP_UI_MISSING_TILE_CACHE_COUNT; i++) {
        if(strcmp(s_missing_tile_keys[i], key) == 0) {
            return true;
        }
    }
    return false;
}

static void remember_missing_tile_key(const char * key)
{
    snprintf(s_missing_tile_keys[s_missing_tile_next],
             sizeof(s_missing_tile_keys[s_missing_tile_next]), "%s", key);
    s_missing_tile_next = (s_missing_tile_next + 1) % MAP_UI_MISSING_TILE_CACHE_COUNT;
}

static bool tile_slot_ready_with_key(int32_t idx, const char * key)
{
    return idx >= 0 && idx < 9 &&
           s_tile_load_state[idx] == TILE_LOAD_IDLE &&
           s_tile_keys[idx][0] != '\0' &&
           s_tile_source[idx] == 'R' &&
           strcmp(s_tile_keys[idx], key) == 0;
}

static int32_t find_reusable_tile_slot(const char * key, const bool processed[9])
{
    for(int32_t i = 0; i < 9; i++) {
        if(!processed[i] && tile_slot_ready_with_key(i, key)) {
            return i;
        }
    }
    return -1;
}

template <typename T>
static void swap_value(T & a, T & b)
{
    T temp = a;
    a = b;
    b = temp;
}

static void swap_tile_slots(int32_t a, int32_t b)
{
    if(a == b) {
        return;
    }

    swap_value(s_tile_dsc[a], s_tile_dsc[b]);
    swap_value(s_tile_rgb565[a], s_tile_rgb565[b]);
    swap_value(s_tile_source[a], s_tile_source[b]);
    swap_value(s_tile_load_result[a], s_tile_load_result[b]);

    char path_tmp[sizeof(s_tile_paths[0])];
    memcpy(path_tmp, s_tile_paths[a], sizeof(path_tmp));
    memcpy(s_tile_paths[a], s_tile_paths[b], sizeof(s_tile_paths[a]));
    memcpy(s_tile_paths[b], path_tmp, sizeof(s_tile_paths[b]));

    char key_tmp[sizeof(s_tile_keys[0])];
    memcpy(key_tmp, s_tile_keys[a], sizeof(key_tmp));
    memcpy(s_tile_keys[a], s_tile_keys[b], sizeof(s_tile_keys[a]));
    memcpy(s_tile_keys[b], key_tmp, sizeof(s_tile_keys[b]));

    char load_key_tmp[sizeof(s_tile_load_keys[0])];
    memcpy(load_key_tmp, s_tile_load_keys[a], sizeof(load_key_tmp));
    memcpy(s_tile_load_keys[a], s_tile_load_keys[b], sizeof(s_tile_load_keys[a]));
    memcpy(s_tile_load_keys[b], load_key_tmp, sizeof(s_tile_load_keys[b]));

    uint8_t state_tmp = s_tile_load_state[a];
    s_tile_load_state[a] = s_tile_load_state[b].load();
    s_tile_load_state[b] = state_tmp;
}

static bool load_rgb565_tile(const char * path, int32_t idx)
{
    if(s_tile_rgb565[idx] == NULL) {
        s_tile_rgb565[idx] = (uint8_t *)heap_caps_malloc(
            TILE_BYTES_RGB565, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if(s_tile_rgb565[idx] == NULL) {
            s_tile_rgb565[idx] = (uint8_t *)heap_caps_malloc(TILE_BYTES_RGB565, MALLOC_CAP_8BIT);
        }
        if(s_tile_rgb565[idx] == NULL) {
            ESP_LOGE(TAG, "Failed to allocate RGB565 tile buffer idx=%ld", (long)idx);
            return false;
        }
    }

    FILE * file = fopen(path, "rb");
    if(file == NULL) {
        return false;
    }

    size_t bytes_read = fread(s_tile_rgb565[idx], 1, TILE_BYTES_RGB565, file);
    fclose(file);

    if(bytes_read != TILE_BYTES_RGB565) {
        ESP_LOGW(TAG, "Bad RGB565 tile size idx=%ld path=%s read=%lu",
                 (long)idx, path, (unsigned long)bytes_read);
        return false;
    }

    s_tile_dsc[idx] = {};
    s_tile_dsc[idx].header.magic = LV_IMAGE_HEADER_MAGIC;
    s_tile_dsc[idx].header.cf = LV_COLOR_FORMAT_RGB565;
    s_tile_dsc[idx].header.flags = 0;
    s_tile_dsc[idx].header.w = TILE_SIZE;
    s_tile_dsc[idx].header.h = TILE_SIZE;
    s_tile_dsc[idx].header.stride = TILE_SIZE * 2;
    s_tile_dsc[idx].data_size = TILE_BYTES_RGB565;
    s_tile_dsc[idx].data = s_tile_rgb565[idx];
    return true;
}

static bool is_decimal_name(const char * text)
{
    if(text == NULL || text[0] == '\0') {
        return false;
    }
    for(const char * p = text; *p != '\0'; p++) {
        if(*p < '0' || *p > '9') {
            return false;
        }
    }
    return true;
}

static bool find_first_existing_tile_in_root(const char * root, const char * extension,
                                             uint8_t zoom, int32_t * tile_x, int32_t * tile_y)
{
    char z_path[MAP_SD_TILE_PATH_MAX];
    snprintf(z_path, sizeof(z_path), "%s/%u", root, (unsigned)zoom);

    DIR * z_dir = opendir(z_path);
    if(z_dir == NULL) {
        return false;
    }

    bool found = false;
    struct dirent * x_entry;
    while((x_entry = readdir(z_dir)) != NULL && !found) {
        if(!is_decimal_name(x_entry->d_name)) {
            continue;
        }

        char x_path[MAP_SD_TILE_PATH_MAX];
        snprintf(x_path, sizeof(x_path), "%s/%s", z_path, x_entry->d_name);
        DIR * x_dir = opendir(x_path);
        if(x_dir == NULL) {
            continue;
        }

        struct dirent * y_entry;
        while((y_entry = readdir(x_dir)) != NULL) {
            const char * dot = strrchr(y_entry->d_name, '.');
            if(dot == NULL || strcmp(dot, extension) != 0) {
                continue;
            }

            char y_name[16];
            size_t len = (size_t)(dot - y_entry->d_name);
            if(len == 0 || len >= sizeof(y_name)) {
                continue;
            }
            memcpy(y_name, y_entry->d_name, len);
            y_name[len] = '\0';
            if(!is_decimal_name(y_name)) {
                continue;
            }

            char tile_path[MAP_SD_TILE_PATH_MAX];
            snprintf(tile_path, sizeof(tile_path), "%s/%s", x_path, y_entry->d_name);
            if(file_exists(tile_path)) {
                *tile_x = atoi(x_entry->d_name);
                *tile_y = atoi(y_name);
                found = true;
                break;
            }
        }
        closedir(x_dir);
    }

    closedir(z_dir);
    return found;
}

static bool find_first_existing_tile(uint8_t zoom, int32_t * tile_x, int32_t * tile_y)
{
    if(find_first_existing_tile_in_root(MAP_SD_RGB565_ROOT, ".bin",
                                        zoom, tile_x, tile_y)) {
        return true;
    }
    return find_first_existing_tile_in_root(MAP_SD_TILES_ROOT, ".jpg",
                                            zoom, tile_x, tile_y);
}

static lv_obj_t * create_label(lv_obj_t * parent, const lv_font_t * font,
                               lv_color_t color)
{
    lv_obj_t * label = lv_label_create(parent);
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_color(label, color, 0);
    lv_obj_set_style_bg_opa(label, LV_OPA_TRANSP, 0);
    lv_obj_remove_flag(label, LV_OBJ_FLAG_SCROLLABLE);
    return label;
}

static void draw_marker_triangle(lv_layer_t * layer, float cx, float cy,
                                 float heading_deg, float offset_x, float offset_y,
                                 lv_color_t color, lv_opa_t opa)
{
    MapPoint p0 = rotate_marker_point(0.0f, -30.0f, heading_deg);
    MapPoint p1 = rotate_marker_point(-14.0f, -4.0f, heading_deg);
    MapPoint p2 = rotate_marker_point(14.0f, -4.0f, heading_deg);

    lv_draw_triangle_dsc_t dsc;
    lv_draw_triangle_dsc_init(&dsc);
    dsc.p[0] = precise_point(cx + offset_x + p0.x, cy + offset_y + p0.y);
    dsc.p[1] = precise_point(cx + offset_x + p1.x, cy + offset_y + p1.y);
    dsc.p[2] = precise_point(cx + offset_x + p2.x, cy + offset_y + p2.y);
    dsc.color = color;
    dsc.opa = opa;
    lv_draw_triangle(layer, &dsc);
}

static void draw_marker_circle(lv_layer_t * layer, float cx, float cy,
                               float heading_deg, float offset_x, float offset_y,
                               float local_x, float local_y, int32_t radius,
                               lv_color_t color, lv_opa_t opa)
{
    MapPoint center = rotate_marker_point(local_x, local_y, heading_deg);
    lv_draw_rect_dsc_t dsc;
    lv_draw_rect_dsc_init(&dsc);
    dsc.bg_color = color;
    dsc.bg_opa = opa;
    dsc.radius = LV_RADIUS_CIRCLE;

    int32_t center_x = (int32_t)lroundf(cx + offset_x + center.x);
    int32_t center_y = (int32_t)lroundf(cy + offset_y + center.y);
    lv_area_t area = {
        center_x - radius, center_y - radius,
        center_x + radius, center_y + radius,
    };
    lv_draw_rect(layer, &dsc, &area);
}

static void gps_marker_draw_event(lv_event_t * event)
{
    if(lv_event_get_code(event) != LV_EVENT_DRAW_MAIN) {
        return;
    }

    lv_obj_t * obj = (lv_obj_t *)lv_event_get_target(event);
    lv_layer_t * layer = lv_event_get_layer(event);
    lv_area_t coords;
    lv_obj_get_coords(obj, &coords);

    float cx = (coords.x1 + coords.x2) * 0.5f;
    float cy = (coords.y1 + coords.y2) * 0.5f;
    float heading = (float)normalize_heading(s_heading_deg);

    lv_color_t shadow = lv_color_hex(0x053033);
    lv_color_t fill = lv_color_hex(0x00E5FF);
    lv_color_t center = lv_color_hex(0xFFFFFF);

    draw_marker_triangle(layer, cx, cy, heading, 2.0f, 3.0f, shadow, LV_OPA_60);
    draw_marker_circle(layer, cx, cy, 0.0f, 2.0f, 3.0f, 0.0f, 0.0f,
                       13, shadow, LV_OPA_60);
    draw_marker_triangle(layer, cx, cy, heading, 0.0f, 0.0f, fill, LV_OPA_COVER);
    draw_marker_circle(layer, cx, cy, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                       12, fill, LV_OPA_COVER);
    draw_marker_circle(layer, cx, cy, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                       4, center, LV_OPA_COVER);
}

static void create_zoom_symbol(lv_obj_t * parent, bool plus)
{
    lv_obj_t * horizontal = lv_obj_create(parent);
    lv_obj_remove_style_all(horizontal);
    lv_obj_set_size(horizontal, 38, 7);
    lv_obj_center(horizontal);
    lv_obj_set_style_radius(horizontal, 4, 0);
    lv_obj_set_style_bg_color(horizontal, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_bg_opa(horizontal, LV_OPA_90, 0);
    lv_obj_remove_flag(horizontal, LV_OBJ_FLAG_SCROLLABLE);

    if(plus) {
        lv_obj_t * vertical = lv_obj_create(parent);
        lv_obj_remove_style_all(vertical);
        lv_obj_set_size(vertical, 7, 38);
        lv_obj_center(vertical);
        lv_obj_set_style_radius(vertical, 4, 0);
        lv_obj_set_style_bg_color(vertical, lv_color_hex(0xFFFFFF), 0);
        lv_obj_set_style_bg_opa(vertical, LV_OPA_90, 0);
        lv_obj_remove_flag(vertical, LV_OBJ_FLAG_SCROLLABLE);
    }
}

static void create_location_symbol(lv_obj_t * parent)
{
    lv_obj_t * outer = lv_obj_create(parent);
    lv_obj_remove_style_all(outer);
    lv_obj_set_size(outer, 38, 38);
    lv_obj_center(outer);
    lv_obj_set_style_radius(outer, 19, 0);
    lv_obj_set_style_bg_opa(outer, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(outer, 4, 0);
    lv_obj_set_style_border_color(outer, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_border_opa(outer, LV_OPA_90, 0);
    lv_obj_remove_flag(outer, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t * dot = lv_obj_create(parent);
    lv_obj_remove_style_all(dot);
    lv_obj_set_size(dot, 10, 10);
    lv_obj_center(dot);
    lv_obj_set_style_radius(dot, 5, 0);
    lv_obj_set_style_bg_color(dot, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_bg_opa(dot, LV_OPA_90, 0);
    lv_obj_remove_flag(dot, LV_OBJ_FLAG_SCROLLABLE);
}

static void create_map_control(lv_obj_t * parent, int32_t cx, int32_t cy,
                               int32_t size, const char * text, uint8_t control_id)
{
    lv_obj_t * button = lv_obj_create(parent);
    lv_obj_remove_style_all(button);
    lv_obj_set_size(button, size, size);
    lv_obj_set_pos(button, cx - size / 2, cy - size / 2);
    lv_obj_set_style_radius(button, size / 2, 0);
    lv_obj_set_style_bg_color(button, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(button, LV_OPA_30, 0);
    lv_obj_set_style_border_width(button, 2, 0);
    lv_obj_set_style_border_color(button, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_border_opa(button, LV_OPA_60, 0);
    lv_obj_remove_flag(button, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(button, LV_OBJ_FLAG_CLICKABLE);

    if(strcmp(text, "+") == 0 || strcmp(text, "-") == 0) {
        create_zoom_symbol(button, strcmp(text, "+") == 0);
    }
    else if(strcmp(text, "loc") == 0) {
        create_location_symbol(button);
    }
    else {
        lv_obj_t * label = create_label(button, &lv_font_montserrat_28, lv_color_hex(0xFFFFFF));
        lv_obj_set_style_text_opa(label, LV_OPA_80, 0);
        lv_label_set_text(label, text);
        lv_obj_center(label);
    }

    if(control_id < (sizeof(s_control_btn) / sizeof(s_control_btn[0]))) {
        s_control_btn[control_id] = button;
    }
}

static void map_ui_create(void)
{
    s_screen = lv_obj_create(NULL);
    lv_obj_remove_flag(s_screen, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(s_screen, MAP_SP_W, MAP_SP_H);
    lv_obj_set_style_bg_color(s_screen, lv_color_hex(0x101814), 0);
    lv_obj_set_style_bg_opa(s_screen, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_screen, 0, 0);
    lv_obj_set_style_pad_all(s_screen, 0, 0);

    s_root = lv_obj_create(s_screen);
    lv_obj_remove_style_all(s_root);
    lv_obj_set_size(s_root, MAP_SP_W, MAP_SP_H);
    lv_obj_set_pos(s_root, 0, 0);
    lv_obj_remove_flag(s_root, LV_OBJ_FLAG_SCROLLABLE);

    s_canvas = lv_obj_create(s_root);
    lv_obj_remove_style_all(s_canvas);
    lv_obj_set_size(s_canvas, MAP_SP_W, MAP_SP_H);
    lv_obj_set_pos(s_canvas, 0, 0);
    lv_obj_set_style_bg_color(s_canvas, lv_color_hex(0xEEF3EA), 0);
    lv_obj_set_style_bg_opa(s_canvas, LV_OPA_COVER, 0);
    lv_obj_remove_flag(s_canvas, LV_OBJ_FLAG_SCROLLABLE);

    for(int32_t i = 0; i < 9; i++) {
        s_tile_img[i] = lv_image_create(s_canvas);
        lv_obj_set_size(s_tile_img[i], TILE_SIZE, TILE_SIZE);
        lv_obj_remove_flag(s_tile_img[i], LV_OBJ_FLAG_SCROLLABLE);
        s_tile_paths[i][0] = '\0';
        s_tile_keys[i][0] = '\0';
        s_tile_source[i] = '\0';
    }

    lv_obj_t * center_h = lv_obj_create(s_root);
    lv_obj_remove_style_all(center_h);
    lv_obj_set_size(center_h, 24, 2);
    lv_obj_align(center_h, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_style_bg_color(center_h, lv_color_hex(0xFF2E4D), 0);
    lv_obj_set_style_bg_opa(center_h, LV_OPA_COVER, 0);
    lv_obj_remove_flag(center_h, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t * center_v = lv_obj_create(s_root);
    lv_obj_remove_style_all(center_v);
    lv_obj_set_size(center_v, 2, 24);
    lv_obj_align(center_v, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_style_bg_color(center_v, lv_color_hex(0xFF2E4D), 0);
    lv_obj_set_style_bg_opa(center_v, LV_OPA_COVER, 0);
    lv_obj_remove_flag(center_v, LV_OBJ_FLAG_SCROLLABLE);

    s_gps_marker = lv_obj_create(s_canvas);
    lv_obj_remove_style_all(s_gps_marker);
    lv_obj_set_size(s_gps_marker, MAP_GPS_MARKER_SIZE, MAP_GPS_MARKER_SIZE);
    lv_obj_set_pos(s_gps_marker,
                   MAP_SP_W / 2 - MAP_GPS_MARKER_HALF,
                   MAP_SP_H / 2 - MAP_GPS_MARKER_HALF);
    lv_obj_remove_flag(s_gps_marker, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(s_gps_marker, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(s_gps_marker, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_event_cb(s_gps_marker, gps_marker_draw_event, LV_EVENT_DRAW_MAIN, NULL);

    lv_obj_t * top_panel = lv_obj_create(s_root);
    lv_obj_remove_style_all(top_panel);
    lv_obj_set_size(top_panel, MAP_SP_W - 64, 46);
    lv_obj_align(top_panel, LV_ALIGN_TOP_MID, 0, 18);
    lv_obj_set_style_radius(top_panel, 6, 0);
    lv_obj_set_style_bg_color(top_panel, lv_color_hex(0x07100C), 0);
    lv_obj_set_style_bg_opa(top_panel, LV_OPA_70, 0);
    lv_obj_set_style_border_width(top_panel, 1, 0);
    lv_obj_set_style_border_color(top_panel, lv_color_hex(0x385044), 0);
    lv_obj_remove_flag(top_panel, LV_OBJ_FLAG_SCROLLABLE);

    s_title_label = create_label(top_panel, &lv_font_montserrat_14, lv_color_hex(0xE8FFF4));
    lv_obj_set_size(s_title_label, 46, 28);
    lv_obj_set_style_text_align(s_title_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_bg_color(s_title_label, lv_color_hex(0x178C68), 0);
    lv_obj_set_style_bg_opa(s_title_label, LV_OPA_90, 0);
    lv_obj_set_style_radius(s_title_label, 14, 0);
    lv_obj_set_style_pad_top(s_title_label, 6, 0);
    lv_label_set_text(s_title_label, "z9");
    lv_obj_align(s_title_label, LV_ALIGN_LEFT_MID, 10, 0);

    s_status_label = create_label(top_panel, &app_font_22, lv_color_hex(0xFFF2A8));
    lv_obj_set_width(s_status_label, MAP_SP_W - 146);
    lv_obj_set_style_text_align(s_status_label, LV_TEXT_ALIGN_LEFT, 0);
    lv_label_set_text(s_status_label, "SD checking...");
    lv_obj_align(s_status_label, LV_ALIGN_LEFT_MID, 68, 0);

    s_position_label = create_label(s_root, &lv_font_montserrat_14, lv_color_hex(0xE8FFF4));
    lv_obj_set_width(s_position_label, MAP_SP_W - 48);
    lv_obj_set_style_text_align(s_position_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(s_position_label, LV_ALIGN_BOTTOM_MID, 0, -18);
    lv_obj_set_style_bg_color(s_position_label,lv_color_hex(0x07100C),0);
    lv_obj_set_style_bg_opa(s_position_label,LV_OPA_70,0);
    // Keep the required attribution in a single line under the source badge.
    lv_obj_t *credit=create_label(s_root,&lv_font_montserrat_14,lv_color_white());
    lv_label_set_text(credit,"Copyright OpenStreetMap contributors");
    lv_obj_set_style_bg_color(credit,lv_color_hex(0x07100C),0);
    lv_obj_set_style_bg_opa(credit,LV_OPA_COVER,0);
    lv_obj_set_style_pad_hor(credit,5,0);
    lv_obj_align(credit,LV_ALIGN_TOP_LEFT,32,64);

    int32_t zoom_cx = MAP_SP_W - 70;
    create_map_control(s_root, zoom_cx, MAP_SP_H / 2 - 110, 82, "+", 5);
    create_map_control(s_root, zoom_cx, MAP_SP_H / 2, 82, "-", 6);
    create_map_control(s_root, zoom_cx, MAP_SP_H / 2 + 110, 82, "loc", 7);

#if ACTIVE_SCREEN_TYPE == SCREEN_TYPE_AXS15260_452_1280
    // The strip screen uses the center panel as a page carousel.  Keep map
    // panning inside the canvas and provide explicit page navigation below it.
    int32_t page_nav_y = MAP_SP_H - 30;
    create_map_control(s_root, 70, page_nav_y, 56, LV_SYMBOL_LEFT, 8);
    create_map_control(s_root, MAP_SP_W - 70, page_nav_y, 56, LV_SYMBOL_RIGHT, 9);
#endif
}

void map_ui_set_zoom(uint8_t zoom)
{
    int32_t zoom_value = zoom;
    if(zoom_value < MAP_UI_MIN_ZOOM) {
        zoom_value = MAP_UI_MIN_ZOOM;
    }
    if(zoom_value > MAP_UI_MAX_ZOOM) {
        zoom_value = MAP_UI_MAX_ZOOM;
    }
    zoom = (uint8_t)zoom_value;
    if(s_zoom != zoom) {
        s_last_motion=millis();
        s_zoom = zoom;
        s_last_center_x = INT32_MIN;
        s_last_center_y = INT32_MIN;
        clear_missing_tile_cache();
    }
}

void map_ui_pan_by_pixels(int32_t dx, int32_t dy)
{
    if(dx == 0 && dy == 0) {
        return;
    }

    if(!s_center_initialized) {
        s_center_lat = MAP_UI_DEFAULT_LAT;
        s_center_lon = MAP_UI_DEFAULT_LON;
        s_center_initialized = true;
    }

    s_follow_gps = false;
    s_last_motion=millis();
    s_user_panned_map = true;
    double tile_x = lon_to_tile_x(s_center_lon, s_zoom);
    double tile_y = lat_to_tile_y(s_center_lat, s_zoom);
    tile_x -= (double)dx / (double)TILE_SIZE;
    tile_y -= (double)dy / (double)TILE_SIZE;
    set_center_from_tile(tile_x, tile_y, s_zoom);

    s_pending_redraw = true;
}

static void update_gps_marker_position(gps_data_t gps_data, double center_world_x,
                                       double center_world_y, bool gps_valid)
{
    if(s_gps_marker == NULL) {
        return;
    }

    if(!gps_valid) {
        lv_obj_add_flag(s_gps_marker, LV_OBJ_FLAG_HIDDEN);
        return;
    }

    double gps_tile_x_f = lon_to_tile_x(gps_data.longitude, s_zoom);
    double gps_tile_y_f = lat_to_tile_y(gps_data.latitude, s_zoom);
    double gps_world_x = gps_tile_x_f * (double)TILE_SIZE;
    double gps_world_y = gps_tile_y_f * (double)TILE_SIZE;
    int32_t marker_x = MAP_SP_W / 2 + (int32_t)lround(gps_world_x - center_world_x);
    int32_t marker_y = MAP_SP_H / 2 + (int32_t)lround(gps_world_y - center_world_y);

    TickType_t now_tick = xTaskGetTickCount();
    if((int32_t)(now_tick - s_last_marker_log_tick) >= (int32_t)pdMS_TO_TICKS(1000)) {
        s_last_marker_log_tick = now_tick;
        ESP_LOGI(TAG,
                 "marker z%u mode=%s panned=%d center=%.6f,%.6f gps=%.6f,%.6f "
                 "center_world=%.1f,%.1f gps_world=%.1f,%.1f marker=%ld,%ld",
                 (unsigned)s_zoom,
                 s_follow_gps ? "GPS" : "Manual",
                 s_user_panned_map ? 1 : 0,
                 s_center_lat,
                 s_center_lon,
                 gps_data.latitude,
                 gps_data.longitude,
                 center_world_x,
                 center_world_y,
                 gps_world_x,
                 gps_world_y,
                 (long)marker_x,
                 (long)marker_y);
    }

    if(marker_x < -MAP_GPS_MARKER_HALF ||
       marker_y < -MAP_GPS_MARKER_HALF ||
       marker_x > MAP_SP_W + MAP_GPS_MARKER_HALF ||
       marker_y > MAP_SP_H + MAP_GPS_MARKER_HALF) {
        lv_obj_add_flag(s_gps_marker, LV_OBJ_FLAG_HIDDEN);
        return;
    }

    lv_obj_remove_flag(s_gps_marker, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_pos(s_gps_marker,
                   marker_x - MAP_GPS_MARKER_HALF,
                   marker_y - MAP_GPS_MARKER_HALF);
    lv_obj_invalidate(s_gps_marker);
}

void map_ui_set_heading(int16_t heading)
{
    heading = normalize_heading(heading);
    if(s_has_heading && s_heading_deg == heading) {
        return;
    }

    s_heading_deg = heading;
    s_has_heading = true;
    if(s_gps_marker != NULL) {
        lv_obj_invalidate(s_gps_marker);
    }
}

static void follow_last_gps_if_valid(void)
{
    if(!s_has_last_gps_data || !gps_has_valid_position(s_last_gps_data)) {
        return;
    }

    s_center_lat = s_last_gps_data.latitude;
    s_center_lon = s_last_gps_data.longitude;
    s_center_initialized = true;
    s_follow_gps = true;
    s_user_panned_map = false;
}

void map_ui_zoom_in(void)
{
    if(s_zoom < MAP_UI_MAX_ZOOM) {
        uint8_t old_zoom = s_zoom;
        map_ui_set_zoom(s_zoom + 1);
        s_pending_redraw = true;
        s_urgent_redraw = true;
        ESP_LOGI(TAG, "zoom in %u -> %u", (unsigned)old_zoom, (unsigned)s_zoom);
    }
    else {
        set_status_override(i18n_get(I18N_MAP_MAX_ZOOM));
        s_pending_redraw = true;
        s_urgent_redraw = true;
        ESP_LOGI(TAG, "zoom in ignored at max z%u", (unsigned)s_zoom);
    }
}

void map_ui_zoom_out(void)
{
    if(s_zoom > MAP_UI_MIN_ZOOM) {
        uint8_t old_zoom = s_zoom;
        map_ui_set_zoom(s_zoom - 1);
        s_pending_redraw = true;
        s_urgent_redraw = true;
        ESP_LOGI(TAG, "zoom out %u -> %u", (unsigned)old_zoom, (unsigned)s_zoom);
    }
    else {
        ESP_LOGI(TAG, "zoom out ignored at min z%u", (unsigned)s_zoom);
    }
}

void map_ui_center_on_gps(void)
{
    // Return to the configured offline map center or first available tile.
    s_center_initialized=false;
    s_user_panned_map=false;
    s_follow_gps=true;
    s_pending_redraw=s_urgent_redraw=true;
}

void map_ui_set_control_active(uint8_t control)
{
    if(s_active_control == control) {
        return;
    }

    if(s_active_control < (sizeof(s_control_btn) / sizeof(s_control_btn[0])) &&
       s_control_btn[s_active_control] != NULL) {
        lv_obj_set_style_bg_color(s_control_btn[s_active_control], lv_color_hex(0x000000), 0);
        lv_obj_set_style_bg_opa(s_control_btn[s_active_control], LV_OPA_30, 0);
        lv_obj_set_style_border_color(s_control_btn[s_active_control], lv_color_hex(0xFFFFFF), 0);
        lv_obj_set_style_border_opa(s_control_btn[s_active_control], LV_OPA_60, 0);
    }

    s_active_control = control;
    if(s_active_control < (sizeof(s_control_btn) / sizeof(s_control_btn[0])) &&
       s_control_btn[s_active_control] != NULL) {
        lv_obj_set_style_bg_color(s_control_btn[s_active_control], lv_color_hex(0x21C97A), 0);
        lv_obj_set_style_bg_opa(s_control_btn[s_active_control], LV_OPA_70, 0);
        lv_obj_set_style_border_color(s_control_btn[s_active_control], lv_color_hex(0xFFFFFF), 0);
        lv_obj_set_style_border_opa(s_control_btn[s_active_control], LV_OPA_COVER, 0);
    }
}

bool map_ui_has_pending_redraw(void)
{
    return s_pending_redraw || osm_complete() || (s_next_fetch && (int32_t)(millis()-s_next_fetch)>=0);
}

bool map_ui_has_urgent_redraw(void)
{
    return s_urgent_redraw;
}

void map_ui_finish_interaction(void)
{
    if(s_pending_redraw) {
        s_urgent_redraw = true;
    }
}

// SD initialization can block for hundreds of milliseconds with no card.
// The map already polls once per second; let the next refresh pick up success.
static bool map_card_ready(){
    if(map_sd_is_mounted()) return true;
    static uint32_t retry_after=0;
    uint32_t now=millis();
    if((int32_t)(now-retry_after)>=0){
        retry_after=now+3000;
        ensure_tile_loader_task();
        if(s_tile_load_task){
            TileLoadRequest mount={};
            mount.idx=-1;
            xQueueSend(s_tile_load_queue,&mount,0);
        }
    }
    return false;
}

// Keep OSM and the user's QGIS data in different key spaces. Consume
// results on the LVGL thread, never write into a buffer being drawn or read by SD.
static void collect_osm(){
    char key[28];
    uint16_t *pixels=nullptr;
    bool cached=false;
    if(!osm_take(key,&pixels,&cached)) return;
    if(!pixels){
        strlcpy(s_osm_failed[s_failure_idx++%9],key,sizeof key);
        return;
    }
    s_from_disk=cached;
    int victim=find_tile_cache_victim();
    if(victim>=0){
        free(s_tile_cache_rgb565[victim]);
        s_tile_cache_rgb565[victim]=reinterpret_cast<uint8_t*>(pixels);
        pixels=nullptr;
        snprintf(s_tile_cache_keys[victim],28,"@%.26s",key);
        s_tile_cache_used[victim]=++s_tile_cache_clock;
    }
    free(pixels);
}

static bool osm_failed_recently(const char *key){
    if(!osm_backoff()) return false;
    for(auto &failed:s_osm_failed) if(!strcmp(key,failed)) return true;
    return false;
}

void map_ui_draw_at(gps_data_t gps_data, int32_t x, int32_t y)
{
    s_last_gps_data = gps_data;
    s_has_last_gps_data = true;

    if(s_screen == NULL) {
        map_ui_create();
    }

    bool root_parent_changed = false;
    if(!s_embedded_draw && lv_obj_get_parent(s_root) != s_screen) {
        lv_obj_set_parent(s_root, s_screen);
        root_parent_changed = true;
    }

    if(root_parent_changed || s_canvas_x != x || s_canvas_y != y) {
        s_canvas_x = x;
        s_canvas_y = y;
        lv_obj_set_pos(s_root, x, y);
    }

    collect_osm();
    const bool online=ges_show_type==7 && osm_wifi_ready();
    if(online!=s_was_online){
        clear_missing_tile_cache();
        memset(s_osm_failed,0,sizeof s_osm_failed);
        s_was_online=online;
    }
    char candidate[28]{};
    int best=INT32_MAX;
    const bool moving=millis()-s_last_motion<180;
    bool mounted = map_card_ready();
    if(mounted != s_last_mounted) {
        ESP_LOGI(TAG, "SD mounted state changed: %d", mounted ? 1 : 0);
        s_last_mounted = mounted;
    }

    bool gps_valid = gps_has_valid_position(gps_data);
    if(gps_valid && !s_user_panned_map) {
        s_follow_gps = true;
    }
    if(!s_center_initialized || (s_follow_gps && gps_valid)) {
        s_center_lat = gps_valid ? gps_data.latitude : MAP_UI_DEFAULT_LAT;
        s_center_lon = gps_valid ? gps_data.longitude : MAP_UI_DEFAULT_LON;
        s_center_initialized = true;
    }

    double lat = s_center_lat;
    double lon = s_center_lon;
    lat = clamp_double(lat, -85.05112878, 85.05112878);
    lon = clamp_double(lon, -180.0, 180.0);
    s_center_lat = lat;
    s_center_lon = lon;

    double tile_x_f = lon_to_tile_x(lon, s_zoom);
    double tile_y_f = lat_to_tile_y(lat, s_zoom);
    int32_t center_tile_x = (int32_t)floor(tile_x_f);
    int32_t center_tile_y = (int32_t)floor(tile_y_f);
    int32_t max_tile = (1 << s_zoom) - 1;

    center_tile_x = LV_CLAMP(0, center_tile_x, max_tile);
    center_tile_y = LV_CLAMP(0, center_tile_y, max_tile);

    int32_t center_px_x = (int32_t)((tile_x_f - floor(tile_x_f)) * TILE_SIZE);
    int32_t center_px_y = (int32_t)((tile_y_f - floor(tile_y_f)) * TILE_SIZE);

    if(!online && !gps_valid && s_follow_gps && mounted) {
        char default_path[MAP_SD_TILE_PATH_MAX];
        if(MAP_UI_USE_RGB565_TILES) {
            snprintf(default_path, sizeof(default_path), MAP_SD_RGB565_TILE_PATH_FORMAT,
                     (unsigned)s_zoom, (long)center_tile_x, (long)center_tile_y);
        }
        else {
            snprintf(default_path, sizeof(default_path), MAP_SD_JPG_TILE_PATH_FORMAT,
                     (unsigned)s_zoom, (long)center_tile_x, (long)center_tile_y);
        }

        bool default_tile_exists = file_exists(default_path);
        if(!default_tile_exists && MAP_UI_USE_RGB565_TILES) {
            snprintf(default_path, sizeof(default_path), MAP_SD_JPG_TILE_PATH_FORMAT,
                     (unsigned)s_zoom, (long)center_tile_x, (long)center_tile_y);
            default_tile_exists = file_exists(default_path);
        }

        if(!default_tile_exists && find_first_existing_tile(s_zoom, &center_tile_x, &center_tile_y)) {
            center_px_x = TILE_SIZE / 2;
            center_px_y = TILE_SIZE / 2;
            set_center_from_tile((double)center_tile_x + 0.5, (double)center_tile_y + 0.5, s_zoom);
            ESP_LOGI(TAG, "No GPS fix, using first existing z%u tile %ld/%ld",
                     (unsigned)s_zoom, (long)center_tile_x, (long)center_tile_y);
        }
    }

    bool center_changed = center_tile_x != s_last_center_x || center_tile_y != s_last_center_y;
    s_last_center_x = center_tile_x;
    s_last_center_y = center_tile_y;

    int32_t loaded_this_draw = 0;
    bool more_tiles_pending = false;
    bool processed_slots[9] = {};

    const int order[]={0,-1,1};
    for(int row:order) {
        for(int col:order) {
            int32_t idx = (row + 1) * 3 + (col + 1);
            int32_t tile_x = center_tile_x + col;
            int32_t tile_y = center_tile_y + row;
            int32_t draw_x = MAP_SP_W / 2 - center_px_x + col * TILE_SIZE;
            int32_t draw_y = MAP_SP_H / 2 - center_px_y + row * TILE_SIZE;

            lv_obj_set_pos(s_tile_img[idx], draw_x, draw_y);

            char key[28];
            snprintf(key, sizeof(key), "%u/%ld/%ld", (unsigned)s_zoom,
                     (long)tile_x, (long)tile_y);

            bool valid=tile_x>=0 && tile_y>=0 && tile_x<=max_tile && tile_y<=max_tile;
            bool onscreen=draw_x<MAP_SP_W && draw_y<MAP_SP_H &&
                          draw_x+TILE_SIZE>0 && draw_y+TILE_SIZE>0;
            char low_key[28];
            snprintf(low_key,sizeof low_key,"~%.26s",key);
            if(online && valid && onscreen){
                char osm_key[28];
                snprintf(osm_key,sizeof osm_key,"@%.26s",key);
                if(!strcmp(s_tile_keys[idx],osm_key)){
                    processed_slots[idx]=true;
                    continue;
                }
                int cache=find_cached_tile(osm_key);
                if(cache>=0){
                    auto state=s_tile_load_state[idx].load();
                    if(state==TILE_LOAD_QUEUED || state==TILE_LOAD_LOADING){
                        more_tiles_pending=true;
                        processed_slots[idx]=true;
                        continue;
                    }
                    if(restore_tile_cache_to_slot(cache,idx,osm_key)){
                        processed_slots[idx]=true;
                        continue;
                    }
                }
                int dx=draw_x+TILE_SIZE/2-MAP_SP_W/2,dy=draw_y+TILE_SIZE/2-MAP_SP_H/2;
                int score=dx*dx+dy*dy;
                // Start the centre request as soon as the view settles.
                // A short grace period lets the SD slot finish mounting.
                static uint32_t first_frame=millis();
                bool checked=mounted || millis()-first_frame>350;
                if(!checked) more_tiles_pending=true;
                if(checked && score<best && !osm_active(key) && !osm_failed_recently(key)){
                    best=score;
                    strlcpy(candidate,key,sizeof candidate);
                }
            }
            if(!valid || !mounted || !onscreen) {
                lv_obj_add_flag(s_tile_img[idx], LV_OBJ_FLAG_HIDDEN);
                s_tile_keys[idx][0] = '\0';
                s_tile_source[idx] = '\0';
                processed_slots[idx] = true;
                continue;
            }

            if(!strcmp(s_tile_keys[idx],low_key)){
                processed_slots[idx]=true;
                continue;
            }
            if(center_changed || strcmp(s_tile_keys[idx], key) != 0) {
                bool loaded = false;

                if(s_tile_load_state[idx] == TILE_LOAD_DONE) {
                    const char * loaded_key = s_tile_load_keys[idx];
                    if(s_tile_load_result[idx] && loaded_key[0] != '\0') {
                        remember_tile_cache_from_slot(idx, loaded_key);
                        bool disk=loaded_key[0]=='@';
                        if((disk && online && !strcmp(loaded_key+1,key)) || !strcmp(loaded_key,key) || !strcmp(loaded_key,low_key)) {
                            if(disk) s_from_disk=true;
                            prepare_rgb565_tile_dsc(idx);
                            lv_image_cache_drop(&s_tile_dsc[idx]);
                            lv_image_set_src(s_tile_img[idx], &s_tile_dsc[idx]);
                            snprintf(s_tile_keys[idx], sizeof(s_tile_keys[idx]), "%s", loaded_key);
                            s_tile_source[idx] = 'R';
                            lv_obj_remove_flag(s_tile_img[idx], LV_OBJ_FLAG_HIDDEN);
                            loaded = true;
                        }
                    }
                    else if(loaded_key[0] != '\0') {
                        remember_missing_tile_key(loaded_key);
                    }
                    s_tile_load_state[idx] = TILE_LOAD_IDLE;
                    if(online) more_tiles_pending=true;
                }

                if(loaded) {
                    processed_slots[idx] = true;
                    continue;
                }

                if(s_tile_load_state[idx] == TILE_LOAD_QUEUED ||
                   s_tile_load_state[idx] == TILE_LOAD_LOADING) {
                    lv_obj_add_flag(s_tile_img[idx], LV_OBJ_FLAG_HIDDEN);
                    more_tiles_pending = true;
                    processed_slots[idx] = true;
                    continue;
                }

                int32_t reusable_idx = find_reusable_tile_slot(key, processed_slots);
                if(reusable_idx >= 0 && reusable_idx != idx) {
                    swap_tile_slots(idx, reusable_idx);
                    lv_image_set_src(s_tile_img[idx], &s_tile_dsc[idx]);
                    lv_obj_remove_flag(s_tile_img[idx], LV_OBJ_FLAG_HIDDEN);
                    lv_obj_add_flag(s_tile_img[reusable_idx], LV_OBJ_FLAG_HIDDEN);
                    loaded = true;
                }

                if(loaded) {
                    processed_slots[idx] = true;
                    continue;
                }

                int32_t cache_idx = find_cached_tile(key);
                if(cache_idx >= 0 && restore_tile_cache_to_slot(cache_idx, idx, key)) {
                    processed_slots[idx] = true;
                    continue;
                }

                int low=find_cached_tile(low_key);
                if(low>=0 && restore_tile_cache_to_slot(low,idx,low_key)){
                    processed_slots[idx]=true;
                    continue;
                }
                lv_obj_add_flag(s_tile_img[idx], LV_OBJ_FLAG_HIDDEN);
                s_tile_keys[idx][0] = '\0';
                s_tile_source[idx] = '\0';

                if(is_missing_tile_key(key)) {
                    processed_slots[idx] = true;
                    continue;
                }

                if(loaded_this_draw >= MAP_UI_TILE_LOADS_PER_DRAW) {
                    more_tiles_pending = true;
                    processed_slots[idx] = true;
                    continue;
                }

                if(MAP_UI_USE_RGB565_TILES) {
                    char rgb_path[MAP_SD_TILE_PATH_MAX];
                    snprintf(rgb_path, sizeof(rgb_path), MAP_SD_RGB565_TILE_PATH_FORMAT,
                             (unsigned)s_zoom, (long)tile_x, (long)tile_y);
                    if(queue_rgb565_tile_load(idx, key, rgb_path)) {
                        loaded_this_draw++;
                        more_tiles_pending = true;
                        processed_slots[idx] = true;
                        continue;
                    }
                    more_tiles_pending = true;
                    processed_slots[idx] = true;
                    continue;
                }

                if(!loaded && MAP_UI_ALLOW_JPG_FALLBACK) {
#if LV_USE_LODEPNG || LV_USE_LIBPNG
                    char png_path[MAP_SD_TILE_PATH_MAX];
                    snprintf(png_path, sizeof(png_path), MAP_SD_PNG_TILE_PATH_FORMAT,
                             (unsigned)s_zoom, (long)tile_x, (long)tile_y);
                    snprintf(s_tile_paths[idx], sizeof(s_tile_paths[idx]), "A:%s", png_path);
                    snprintf(s_tile_keys[idx], sizeof(s_tile_keys[idx]), "%s", key);

                    if(file_exists(png_path)) {
                        loaded_this_draw++;
                        lv_image_set_src(s_tile_img[idx], s_tile_paths[idx]);
                        s_tile_source[idx] = 'P';
                        lv_obj_remove_flag(s_tile_img[idx], LV_OBJ_FLAG_HIDDEN);
                        loaded = true;
                    }
#endif
                }

                if(!loaded && MAP_UI_ALLOW_JPG_FALLBACK) {
                    char fs_path[MAP_SD_TILE_PATH_MAX];
                    snprintf(fs_path, sizeof(fs_path), MAP_SD_JPG_TILE_PATH_FORMAT,
                             (unsigned)s_zoom, (long)tile_x, (long)tile_y);
                    snprintf(s_tile_paths[idx], sizeof(s_tile_paths[idx]), "A:%s", fs_path);
                    snprintf(s_tile_keys[idx], sizeof(s_tile_keys[idx]), "%s", key);

                    if(file_exists(fs_path)) {
                        loaded_this_draw++;
                        lv_image_set_src(s_tile_img[idx], s_tile_paths[idx]);
                        s_tile_source[idx] = 'J';
                        lv_obj_remove_flag(s_tile_img[idx], LV_OBJ_FLAG_HIDDEN);
                        loaded = true;
                    }
                }

                if(loaded) {
                    lv_obj_remove_flag(s_tile_img[idx], LV_OBJ_FLAG_HIDDEN);
                }
                else {
                    remember_missing_tile_key(key);
                }
            }
            processed_slots[idx] = true;
        }
    }

    s_next_fetch=0;
    if(online && candidate[0] && !osm_backoff()){
        if(moving) s_next_fetch=s_last_motion+180;
        else {
            osm_request(candidate);
            s_next_fetch=millis()+500;
        }
    }
    bool override_active = status_override_active();
    static int shown_zoom=-1;
    if(shown_zoom!=s_zoom){
        lv_label_set_text_fmt(s_title_label,"z%u",(unsigned)s_zoom);
        shown_zoom=s_zoom;
    }
    if(override_active) {
        lv_obj_set_style_text_color(s_status_label, lv_color_hex(0xFFF2A8), 0);
        lv_label_set_text(s_status_label, s_status_override);
    }
    else if(gps_valid) {
        const char * fix_text = !s_follow_gps ? "Manual" : "GPS";
        lv_obj_set_style_text_color(s_status_label, lv_color_hex(0xA9DBC2), 0);
        lv_label_set_text_fmt(s_status_label, "%s  %s  %s",
                              mounted ? "SD OK" : map_sd_last_error(), fix_text,
                              MAP_UI_USE_RGB565_TILES ? "RGB565" : "JPG");
    }
    else {
        int visible=0;
        for(auto *img:s_tile_img) if(!lv_obj_has_flag(img,LV_OBJ_FLAG_HIDDEN)) ++visible;
        int previews=0;
        for(auto &key:s_tile_keys) if(key[0]=='~') ++previews;
        int osm_count=0;
        for(auto &key:s_tile_keys) if(key[0]=='@') ++osm_count;
        static int last_osm_count=-1;
        if(osm_count!=last_osm_count){
            ESP_LOGI(TAG,"OSM visible=%d total=%d Wi-Fi=%d",osm_count,visible,online);
            last_osm_count=osm_count;
        }
        char status[64];
        if(online && osm_count){
            snprintf(status,sizeof status,"%s%s",s_from_disk?"OSM cache":"OSM",previews?" + preview":osm_count<visible?" + SD":"");
        }else if(previews) strlcpy(status,online && !osm_backoff()?"Preview / Loading OSM":"SD preview",sizeof status);
        else if(online && !osm_backoff()) strlcpy(status,visible?"SD / Loading OSM":"Loading OSM...",sizeof status);
        else if(online) strlcpy(status,visible?"SD / OSM unavailable":"OSM unavailable",sizeof status);
        else if(!s_tile_load_task) strlcpy(status,"Tile worker unavailable",sizeof status);
        else if(!mounted) snprintf(status,sizeof status,"SD: %s",map_sd_last_error());
        else if(!visible) strlcpy(status,more_tiles_pending?"Loading tiles...":"No tiles here",sizeof status);
        else snprintf(status,sizeof status,"Offline  Z%u",(unsigned)s_zoom);
        if(strcmp(status,lv_label_get_text(s_status_label))){
            lv_obj_set_style_text_color(s_status_label,lv_color_hex(osm_count?0x92F6B0:0xFFF2A8),0);
            lv_label_set_text(s_status_label,status);
        }
        static int previous=-1;
        if(previous!=visible){
            ESP_LOGI(TAG,"z%u visible=%d mounted=%d pending=%d",(unsigned)s_zoom,visible,mounted,more_tiles_pending);
            previous=visible;
        }
    }
    char pos[48];
    snprintf(pos,sizeof pos,"%.5f, %.5f",lat,lon);
    if(strcmp(pos,lv_label_get_text(s_position_label))) lv_label_set_text(s_position_label,pos);
    update_gps_marker_position(gps_data,
                               tile_x_f * (double)TILE_SIZE,
                               tile_y_f * (double)TILE_SIZE,
                               gps_valid);

    if(!s_embedded_draw && lv_screen_active() != s_screen) {
        lv_screen_load(s_screen);
    }

    s_pending_redraw = more_tiles_pending || override_active;
    s_urgent_redraw = false;
}

void map_ui_draw_embedded_at(gps_data_t gps_data, lv_obj_t * parent, int32_t x, int32_t y)
{
    if(parent == NULL) {
        return;
    }

    s_embedded_draw = true;
    map_ui_draw_at(gps_data, 0, 0);
    s_embedded_draw = false;

    if(s_root == NULL) {
        return;
    }

    if(lv_obj_get_parent(s_root) != parent) {
        lv_obj_set_parent(s_root, parent);
    }
    lv_obj_set_pos(s_root, x, y);
    lv_obj_move_foreground(s_root);

    for(uint8_t i = 0; i < (sizeof(s_control_btn) / sizeof(s_control_btn[0])); i++) {
        if(s_control_btn[i] != NULL) {
            lv_obj_move_foreground(s_control_btn[i]);
        }
    }
}

