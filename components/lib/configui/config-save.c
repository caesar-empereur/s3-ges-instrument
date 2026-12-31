#include "config-save.h"
#include "../refresh/refresh-data.h"

#include "esp_err.h"
#include "esp_log.h"
#include "nvs.h"
#include "nvs_flash.h"
#include <stddef.h>

#define CONFIG_SAVE_NAMESPACE "ui_config"
#define CONFIG_PRESSURE_KEY "pressure_hpa"
#define CONFIG_PRESSURE_LEGACY_KEY "pressure_pa"

/* v1/v2 used different 3D transforms.  v3 stores the driver's final display
 * angles so zeroing cannot change its established inverted-flight behaviour. */
#define CONFIG_ATTITUDE_ZERO_KEY "att_zero_v4"
static const char *const zero_keys[4]={CONFIG_ATTITUDE_ZERO_KEY,"zero_90","zero_180","zero_270"};
static attitude_angles_t attitude_zero[4];
static bool attitude_zero_set[4];
// Factory UI orientation: USB-C on the left, buttons on the right.
// Only an explicit saved menu choice overrides these three quarter-turns.
static uint8_t rotation = 3;
static uint8_t menu_theme = MENU_THEME_CLEAR_ID, speed_source = SPEED_GPS;
static uint8_t attitude_type = 2;
// Same order as the pg_* keys below. The G meter remains hidden by gfx_page_available.
static uint8_t visible_pages[CONFIG_SAVE_ITEM_COUNT-CONFIG_SAVE_PAGE_FIRST]={
    1, 1, 0, 0, 1, 1, // attitude, slope, map, compass, elevation, GPS
    0, 0, 0, 1, 1,    // OBD, 3D road, RPM, speed, G meter
    1,                // flight radar, before attitude on wraparound
};
static bool attitude_zero_valid(attitude_angles_t a)
{
    return isfinite(a.roll) && isfinite(a.pitch) && isfinite(a.yaw)
        && fabsf(a.roll)<=180 && fabsf(a.pitch)<=90 && fabsf(a.yaw)<=360;
}
attitude_angles_t config_save_get_attitude_zero(void) { return attitude_zero[rotation]; }
bool config_save_has_attitude_zero(void) { return attitude_zero_set[rotation]; }
bool config_save_set_attitude_zero(attitude_angles_t zero)
{
    if(!attitude_zero_valid(zero)) return false;
    nvs_handle_t handle;
    esp_err_t err=nvs_open(CONFIG_SAVE_NAMESPACE, NVS_READWRITE, &handle);
    if(err!=ESP_OK) return false;
    err=nvs_set_blob(handle, zero_keys[rotation], &zero, sizeof(zero));
    if(err==ESP_OK) err=nvs_commit(handle);
    nvs_close(handle);
    if(err!=ESP_OK) return false;
    attitude_zero[rotation]=zero;
    attitude_zero_set[rotation]=true;
    return true;
}

static const char * TAG = "config-save";

static const char * const config_keys[CONFIG_SAVE_ITEM_COUNT] = {
    "speed_unit",
    "alt_unit",
    "language",
    "alt_source",
    "beep_en",
    "beep_vol",
    "fps_disp",
    "speed_range",
    "heading_src", "pitch_limit", "roll_limit", "track_mode", "track_interval",
    "alarm_enable",
    "battery_display",
    "brightness",
    "rotation",
    "slope_on", "slope_pitch", "slope_roll", "speed_on", "speed_limit", "rpm_100",
    "rpm_on", "start_sound", "off_sound", "plug_sound", "map_sound", "fix_sound",
    "speed_end", "rpm_end_100", "menu_theme", "speed_src", "att_type",
    "pg_att","pg_slope","pg_map","pg_compass","pg_elevation","pg_gps",
    "pg_obd","pg_road","pg_rpm","pg_speed","pg_g","pg_radar",
};

static const char * const config_names[CONFIG_SAVE_ITEM_COUNT] = {
    "speed_unit",
    "altitude_unit",
    "language",
    "altitude_source",
    "beep_enable",
    "beep_volume",
    "fps_display",
    "speed_range",
    "heading_source", "pitch_limit", "roll_limit", "track_mode", "track_interval",
    "alarm_enable",
    "battery_display",
    "brightness",
    "rotation",
    "slope_on", "slope_pitch", "slope_roll", "speed_on", "speed_limit", "rpm_100",
    "rpm_on", "start_sound", "off_sound", "plug_sound", "map_sound", "fix_sound",
    "speed_end", "rpm_end_100", "menu_theme", "speed_src", "att_type",
    "pg_att","pg_slope","pg_map","pg_compass","pg_elevation","pg_gps",
    "pg_obd","pg_road","pg_rpm","pg_speed","pg_g","pg_radar",
};

uint8_t config_speed_unit = KNOT;
uint8_t config_altitude_unit = METER;
uint8_t config_language = CHINESE;
uint8_t config_altitude_source = PRESSURE;
uint8_t config_beep_enable = CONFIG_BEEP_ENABLE_DEFAULT;
uint8_t config_beep_volume = CONFIG_BEEP_VOLUME_DEFAULT;
uint8_t config_fps_display = CONFIG_FPS_DISPLAY_DEFAULT;
static uint8_t display_brightness = BRIGHTNESS_MAX;
static uint8_t battery_display = BATTERY_DISPLAY_ON;
uint8_t config_speed_range = CONFIG_SPEED_RANGE_DEFAULT;
static uint8_t heading_source = HEADING_MAGNETIC;
static uint8_t slope_enable = 1, slope_pitch = 20, slope_roll = 20;
static uint8_t rpm_enable=1, start_sound=1, off_sound=1, plug_sound=1, map_sound=1, fix_sound=1;
static uint8_t speed_enable = 1, speed_limit = 120, rpm_hundreds = 30;
static uint8_t speed_end = 200, rpm_end_hundreds = 70;
static uint8_t pitch_limit = 45;
static uint8_t alarm_enable = 1; // Preserve the previous enabled behaviour on upgrade.
static uint8_t roll_limit = 45;
static uint8_t track_mode = TRACK_MANUAL;
static uint8_t track_interval = 3;
uint32_t config_pressure_hpa = CONFIG_PRESSURE_DEFAULT_HPA;

static bool config_pressure_is_valid(uint32_t pressure_hpa)
{
    return pressure_hpa >= CONFIG_PRESSURE_MIN_HPA
           && pressure_hpa <= CONFIG_PRESSURE_MAX_HPA;
}

static uint8_t * config_value_ptr(config_save_item_t item)
{
    if(item>=CONFIG_SAVE_PAGE_FIRST && item<CONFIG_SAVE_ITEM_COUNT)
        return &visible_pages[item-CONFIG_SAVE_PAGE_FIRST];
    switch(item) {
        case CONFIG_SAVE_SPEED_SOURCE: return &speed_source;
        case CONFIG_SAVE_ATTITUDE_TYPE: return &attitude_type;
        case CONFIG_SAVE_SPEED_UNIT:
            return &config_speed_unit;
        case CONFIG_SAVE_ALTITUDE_UNIT:
            return &config_altitude_unit;
        case CONFIG_SAVE_LANGUAGE:
            return &config_language;
        case CONFIG_SAVE_ALTITUDE_SOURCE:
            return &config_altitude_source;
        case CONFIG_SAVE_BEEP_ENABLE:
            return &config_beep_enable;
        case CONFIG_SAVE_BEEP_VOLUME:
            return &config_beep_volume;
        case CONFIG_SAVE_FPS_DISPLAY:
            return &config_fps_display;
        case CONFIG_SAVE_BRIGHTNESS: return &display_brightness;
        case CONFIG_SAVE_ROTATION: return &rotation;
        case CONFIG_SAVE_MENU_THEME: return &menu_theme;
        case CONFIG_SAVE_BATTERY_DISPLAY:
            return &battery_display;
        case CONFIG_SAVE_SPEED_RANGE:
            return &config_speed_range;
        case CONFIG_SAVE_HEADING_SOURCE: return &heading_source;
        case CONFIG_SAVE_RPM_ENABLE: return &rpm_enable;
        case CONFIG_SAVE_START_SOUND: return &start_sound;
        case CONFIG_SAVE_OFF_SOUND: return &off_sound;
        case CONFIG_SAVE_PLUG_SOUND: return &plug_sound;
        case CONFIG_SAVE_MAP_SOUND: return &map_sound;
        case CONFIG_SAVE_FIX_SOUND: return &fix_sound;
        case CONFIG_SAVE_SLOPE_ENABLE: return &slope_enable;
        case CONFIG_SAVE_SLOPE_PITCH: return &slope_pitch;
        case CONFIG_SAVE_SLOPE_ROLL: return &slope_roll;
        case CONFIG_SAVE_SPEED_ENABLE: return &speed_enable;
        case CONFIG_SAVE_SPEED_END: return &speed_end;
        case CONFIG_SAVE_RPM_END_HUNDREDS: return &rpm_end_hundreds;
        case CONFIG_SAVE_SPEED_LIMIT: return &speed_limit;
        case CONFIG_SAVE_RPM_HUNDREDS: return &rpm_hundreds;
        case CONFIG_SAVE_PITCH_LIMIT: return &pitch_limit;
        case CONFIG_SAVE_ALARM_ENABLE: return &alarm_enable;
        case CONFIG_SAVE_ROLL_LIMIT: return &roll_limit;
        case CONFIG_SAVE_TRACK_MODE: return &track_mode;
        case CONFIG_SAVE_TRACK_INTERVAL: return &track_interval;
        default:
            return NULL;
    }
}

static bool config_value_is_valid(config_save_item_t item, uint8_t value)
{
    if(item>=CONFIG_SAVE_PAGE_FIRST && item<CONFIG_SAVE_ITEM_COUNT) return value<=1;
    switch(item) {
        case CONFIG_SAVE_SPEED_SOURCE:
        case CONFIG_SAVE_SPEED_UNIT:
        case CONFIG_SAVE_HEADING_SOURCE:
        case CONFIG_SAVE_TRACK_MODE:
        case CONFIG_SAVE_RPM_ENABLE:
        case CONFIG_SAVE_START_SOUND:
        case CONFIG_SAVE_OFF_SOUND:
        case CONFIG_SAVE_PLUG_SOUND:
        case CONFIG_SAVE_MAP_SOUND:
        case CONFIG_SAVE_FIX_SOUND:
        case CONFIG_SAVE_SLOPE_ENABLE:
        case CONFIG_SAVE_SPEED_ENABLE:
        case CONFIG_SAVE_ALARM_ENABLE:
        case CONFIG_SAVE_ALTITUDE_UNIT:
        case CONFIG_SAVE_LANGUAGE:
        case CONFIG_SAVE_ALTITUDE_SOURCE:
        case CONFIG_SAVE_BEEP_ENABLE:
        case CONFIG_SAVE_FPS_DISPLAY:
        case CONFIG_SAVE_BATTERY_DISPLAY:
            return value <= 1;
        case CONFIG_SAVE_SPEED_RANGE:
            return value <= SPEED_RANGE_960;
        case CONFIG_SAVE_SPEED_LIMIT: return value>=20 && value<=220 && value%5==0;
        case CONFIG_SAVE_SPEED_END: return value>=40 && value<=240 && value%5==0;
        case CONFIG_SAVE_RPM_END_HUNDREDS: return value>=20 && value<=70;
        case CONFIG_SAVE_RPM_HUNDREDS: return value>=10 && value<=60;
        case CONFIG_SAVE_SLOPE_PITCH:
        case CONFIG_SAVE_SLOPE_ROLL:
        case CONFIG_SAVE_PITCH_LIMIT:
        case CONFIG_SAVE_ROLL_LIMIT:
            return value <= 45 && value % 5 == 0;
        case CONFIG_SAVE_TRACK_INTERVAL:
            return value < CONFIG_TRACK_INTERVAL_COUNT;
        case CONFIG_SAVE_BEEP_VOLUME:
            return value <= CONFIG_BEEP_VOLUME_MAX;
        case CONFIG_SAVE_ROTATION: return value < 4;
        case CONFIG_SAVE_ATTITUDE_TYPE: return value==2 || value==3;
        case CONFIG_SAVE_MENU_THEME: return value < MENU_THEME_COUNT;
        case CONFIG_SAVE_BRIGHTNESS: return value >= BRIGHTNESS_MIN && value <= BRIGHTNESS_MAX;
        default:
            return false;
    }
}

int config_visible_page_count(void)
{
    int count=0;
    for(int i=0;i<CONFIG_SAVE_ITEM_COUNT-CONFIG_SAVE_PAGE_FIRST;i++)
        if(gfx_page_available(i) && visible_pages[i]) ++count;
    return count;
}

// Older versions allowed every page. Keep the first eight in menu order.
static void limit_saved_pages(void)
{
    int count=0;
    for(int i=0;i<CONFIG_SAVE_ITEM_COUNT-CONFIG_SAVE_PAGE_FIRST;i++){
        if(!gfx_page_available(i) || !visible_pages[i]) continue;
        if(++count>CONFIG_MAX_VISIBLE_PAGES &&
           !config_save_set((config_save_item_t)(CONFIG_SAVE_PAGE_FIRST+i),0))
            visible_pages[i]=0; // Enforce the limit even if NVS is unavailable.
    }
}

void config_save_init(void)
{
    esp_err_t err = nvs_flash_init();
    if(err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    if(err != ESP_OK) {
        ESP_LOGE(TAG, "NVS init failed: %s", esp_err_to_name(err));
        return;
    }

    nvs_handle_t handle;
    err = nvs_open(CONFIG_SAVE_NAMESPACE, NVS_READONLY, &handle);
    if(err == ESP_ERR_NVS_NOT_FOUND) {
        ESP_LOGI(TAG, "No saved UI configuration, using defaults");
        config_save_print_all();
        return;
    }
    if(err != ESP_OK) {
        ESP_LOGE(TAG, "Open NVS failed: %s", esp_err_to_name(err));
        return;
    }

    for(int item = 0; item < CONFIG_SAVE_ITEM_COUNT; item++) {
        uint8_t saved_value;
        if(nvs_get_u8(handle, config_keys[item], &saved_value) == ESP_OK
           && config_value_is_valid((config_save_item_t)item, saved_value)) {
            *config_value_ptr((config_save_item_t)item) = saved_value;
        }
    }

    // Old firmware only stored a start threshold. Keep compatible settings.
    if(speed_end<speed_limit+20) speed_end=speed_limit+20;
    if(rpm_end_hundreds<rpm_hundreds+10) rpm_end_hundreds=rpm_hundreds+10;

    attitude_angles_t saved_zero;
    size_t zero_size=sizeof(saved_zero);
    esp_err_t zero_err=nvs_get_blob(handle, CONFIG_ATTITUDE_ZERO_KEY, &saved_zero, &zero_size);
    // Offsets saved before correcting the mounting orientation use opposite signs.
    // Leave the original NVS value intact until the user chooses a new reference.
    bool legacy=zero_err==ESP_ERR_NVS_NOT_FOUND;
    if(legacy){
        zero_size=sizeof(saved_zero);
        zero_err=nvs_get_blob(handle,"att_zero_v3",&saved_zero,&zero_size);
    }
    if(zero_err==ESP_OK && zero_size==sizeof(saved_zero) && attitude_zero_valid(saved_zero)) {
        if(legacy){
            saved_zero.roll=-saved_zero.roll;
            saved_zero.pitch=-saved_zero.pitch;
        }
        attitude_zero[0]=saved_zero;
        attitude_zero_set[0]=true;
    }
    for(int i=1;i<4;i++){
        zero_size=sizeof(saved_zero);
        if(nvs_get_blob(handle,zero_keys[i],&saved_zero,&zero_size)==ESP_OK &&
           zero_size==sizeof(saved_zero) && attitude_zero_valid(saved_zero)){
            attitude_zero[i]=saved_zero;
            attitude_zero_set[i]=true;
        }
    }

    uint32_t saved_pressure_hpa;
    bool migrate_legacy_pressure = false;
    if(nvs_get_u32(handle, CONFIG_PRESSURE_KEY, &saved_pressure_hpa) == ESP_OK
       && config_pressure_is_valid(saved_pressure_hpa)) {
        config_pressure_hpa = saved_pressure_hpa;
    }
    else {
        uint32_t saved_pressure_pa;
        if(nvs_get_u32(handle, CONFIG_PRESSURE_LEGACY_KEY, &saved_pressure_pa) == ESP_OK) {
            saved_pressure_hpa = (saved_pressure_pa + 50U) / 100U;
            if(config_pressure_is_valid(saved_pressure_hpa)) {
                config_pressure_hpa = saved_pressure_hpa;
                migrate_legacy_pressure = true;
            }
        }
    }

    nvs_close(handle);

    limit_saved_pages();
    if(migrate_legacy_pressure) {
        config_save_set_pressure(config_pressure_hpa);
    }

    config_save_print_all();
}

void config_save_print_all(void)
{
    ESP_LOGI(TAG, "========== UI configuration ==========");
    ESP_LOGI(TAG, "Effective speed_unit=%u", (unsigned)config_speed_unit);
    ESP_LOGI(TAG, "Effective altitude_unit=%u", (unsigned)config_altitude_unit);
    ESP_LOGI(TAG, "Effective language=%u", (unsigned)config_language);
    ESP_LOGI(TAG, "Effective altitude_source=%u", (unsigned)config_altitude_source);
    ESP_LOGI(TAG, "Effective beep_enable=%u", (unsigned)config_beep_enable);
    ESP_LOGI(TAG, "Effective beep_volume=%u", (unsigned)config_beep_volume);
    ESP_LOGI(TAG, "Effective fps_display=%u (0=on, 1=off)", (unsigned)config_fps_display);
    ESP_LOGI(TAG, "Effective battery_display=%u (0=on, 1=off)", (unsigned)battery_display);
    ESP_LOGI(TAG, "Effective speed_range=%u (0=240, 1=480, 2=960)", (unsigned)config_speed_range);
    ESP_LOGI(TAG, "Effective sea_level_pressure=%lu hPa", (unsigned long)config_pressure_hpa);

    nvs_handle_t handle;
    esp_err_t err = nvs_open(CONFIG_SAVE_NAMESPACE, NVS_READONLY, &handle);
    if(err == ESP_ERR_NVS_NOT_FOUND) {
        ESP_LOGI(TAG, "Flash namespace '%s' does not exist", CONFIG_SAVE_NAMESPACE);
        ESP_LOGI(TAG, "======================================");
        return;
    }
    if(err != ESP_OK) {
        ESP_LOGE(TAG, "Open NVS for printing failed: %s", esp_err_to_name(err));
        ESP_LOGI(TAG, "======================================");
        return;
    }

    for(int item = 0; item < CONFIG_SAVE_ITEM_COUNT; item++) {
        uint8_t value;
        err = nvs_get_u8(handle, config_keys[item], &value);
        if(err == ESP_OK) {
            ESP_LOGI(TAG, "Flash %s=%u", config_names[item], (unsigned)value);
        }
        else {
            ESP_LOGW(TAG, "Flash %s: %s", config_names[item], esp_err_to_name(err));
        }
    }

    uint32_t pressure_hpa;
    err = nvs_get_u32(handle, CONFIG_PRESSURE_KEY, &pressure_hpa);
    if(err == ESP_OK) {
        ESP_LOGI(TAG, "Flash sea_level_pressure=%lu hPa", (unsigned long)pressure_hpa);
    }
    else {
        ESP_LOGW(TAG, "Flash sea_level_pressure: %s", esp_err_to_name(err));
    }

    uint32_t legacy_pressure_pa;
    err = nvs_get_u32(handle, CONFIG_PRESSURE_LEGACY_KEY, &legacy_pressure_pa);
    if(err == ESP_OK) {
        ESP_LOGI(TAG, "Flash legacy pressure=%lu Pa", (unsigned long)legacy_pressure_pa);
    }

    nvs_close(handle);
    ESP_LOGI(TAG, "======================================");
}

bool config_save_set(config_save_item_t item, uint8_t value)
{
    if(!config_value_is_valid(item, value)) {
        return false;
    }

    uint8_t * current_value = config_value_ptr(item);
    if(*current_value == value) {
        return true;
    }

    if(item>=CONFIG_SAVE_PAGE_FIRST && gfx_page_available(item-CONFIG_SAVE_PAGE_FIRST)) {
        int count=config_visible_page_count();
        if(value ? count>=CONFIG_MAX_VISIBLE_PAGES : count<=1) return false;
    }

    nvs_handle_t handle;
    esp_err_t err = nvs_open(CONFIG_SAVE_NAMESPACE, NVS_READWRITE, &handle);
    if(err != ESP_OK) {
        ESP_LOGE(TAG, "Open NVS failed: %s", esp_err_to_name(err));
        return false;
    }

    err = nvs_set_u8(handle, config_keys[item], value);
    if(err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);

    if(err != ESP_OK) {
        ESP_LOGE(TAG, "Save %s failed: %s", config_keys[item], esp_err_to_name(err));
        return false;
    }

    // The IMU task also reads the screen orientation.
    if(item==CONFIG_SAVE_ROTATION) __atomic_store_n(&rotation,value,__ATOMIC_RELEASE);
    else *current_value = value;
    return true;
}

uint8_t config_save_get(config_save_item_t item)
{
    if(item==CONFIG_SAVE_ROTATION) return __atomic_load_n(&rotation,__ATOMIC_ACQUIRE);
    uint8_t * value = config_value_ptr(item);
    return value != NULL ? *value : 0;
}

bool config_save_set_pressure(uint32_t pressure_hpa)
{
    if(!config_pressure_is_valid(pressure_hpa)) {
        ESP_LOGW(TAG, "Reject sea-level pressure %lu hPa, valid range is %u-%u hPa",
                 (unsigned long)pressure_hpa,
                 CONFIG_PRESSURE_MIN_HPA,
                 CONFIG_PRESSURE_MAX_HPA);
        return false;
    }

    nvs_handle_t handle;
    esp_err_t err = nvs_open(CONFIG_SAVE_NAMESPACE, NVS_READWRITE, &handle);
    if(err != ESP_OK) {
        ESP_LOGE(TAG, "Open NVS failed: %s", esp_err_to_name(err));
        return false;
    }

    err = nvs_set_u32(handle, CONFIG_PRESSURE_KEY, pressure_hpa);
    if(err == ESP_OK) {
        err = nvs_commit(handle);
    }

    if(err != ESP_OK) {
        nvs_close(handle);
        ESP_LOGE(TAG, "Save %s failed: %s", CONFIG_PRESSURE_KEY, esp_err_to_name(err));
        return false;
    }

    uint32_t saved_pressure_hpa;
    err = nvs_get_u32(handle, CONFIG_PRESSURE_KEY, &saved_pressure_hpa);
    nvs_close(handle);
    if(err != ESP_OK || saved_pressure_hpa != pressure_hpa) {
        ESP_LOGE(TAG, "Verify %s failed: %s", CONFIG_PRESSURE_KEY, esp_err_to_name(err));
        return false;
    }

    config_pressure_hpa = pressure_hpa;
    ESP_LOGI(TAG, "Saved sea-level pressure: %lu hPa", (unsigned long)pressure_hpa);
    config_save_print_all();
    return true;
}

uint32_t config_save_get_pressure(void)
{
    return config_pressure_hpa;
}
