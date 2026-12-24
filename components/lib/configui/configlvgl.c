#include "ui-memory.h"
#include "configlvgl.h"
#include <math.h>
#include "menu-symbols.h"
#include "config-lvgl-ui.h"
#include "core/lv_obj_scroll_private.h"
#include "config-save.h"
#include "sd-browser-ui.h"
#include "radio-ui.h"
#include "../font/app-font.h"
#include "../gyro/qmi-diag.h"
#include "../gyro/attitude-zero.h"
#include "../gyro/flight-recorder-control.h"

#include "../gesture/attitude-alarm.h"
#include "../i18n/i18n.h"
#include "../audio/audio.h"
#include "../refresh/refresh-data.h"
#include "../lvgl/fps-monitor.h"
#include "esp_err.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_freertos_hooks.h"
#include "../BATTERY/battery.h"
#include "bsp/display.h"
#include <stdio.h>
#include <stdint.h>
#include <string.h>

#include "../lvgl/lvgl-display-init.h"

#include "../gps/gps-link-diag.h"
#include "../gps/track-recorder.h"
#include "../wireless/elm-diag.h"
#define CONFIG_MENU_COUNT 29
#define CONFIG_CATEGORY_COUNT 6
// Reuse one set of rows across categories, including the top level.
#define MENU_ROW_COUNT 8
_Static_assert(CONFIG_CATEGORY_COUNT <= MENU_ROW_COUNT, "Menu row capacity");
/* Center the selected row, with one well-spaced neighbour above and below. */
#define CONFIG_MENU_GAP (CONFIG_SCREEN_H / 3)
#define CONFIG_MENU_CENTER_Y (CONFIG_SCREEN_H / 2)
// Keep a 4-pixel aligned viewport around the widest button. LVGL
// invalidates this whole object on every scroll, including empty margins.
#define CONFIG_MENU_VIEW_W ((CONFIG_MENU_ACTIVE_W + 3) & ~3)
#define CONFIG_MENU_VIEW_Y 0
#define CONFIG_MENU_VIEW_H CONFIG_SCREEN_H
#define CONFIG_MENU_ANIM_MS 160
#define CONFIG_MENU_ANIM_MAX_MS 210
#define CONFIG_TOP_HOTSPOT 72
#define CONFIG_LEFT_HOTSPOT_W 80
#define CONFIG_RETURN_SWIPE_MIN 48
#define CONFIG_SUB_OPTION_GAP 18
#define CONFIG_SUB_LIST_H (CONFIG_SUB_OPTION_SLOT_H * 2 + CONFIG_SUB_OPTION_GAP)
#define CONFIG_SUB_LIST3_H (CONFIG_SUB_OPTION_SLOT_H * 3 + CONFIG_SUB_OPTION_GAP * 2)
#define CONFIG_PRESSURE_KEYPAD_X 40
#define CONFIG_PRESSURE_KEYPAD_Y 215
#define CONFIG_PRESSURE_KEYPAD_W 390
#define CONFIG_PRESSURE_KEYPAD_H 244
#define CONFIG_PRESSURE_KEY_W 123
#define CONFIG_PRESSURE_KEY_H 55
#define CONFIG_PRESSURE_KEY_GAP_X 10
#define CONFIG_PRESSURE_KEY_GAP_Y 8

static const lv_font_t * config_font(void)
{
    return &app_font_28;
}

typedef struct {
    i18n_text_id_t title_id;
    const char * icon;
    uint32_t icon_color;
    lv_obj_t ** screen;
    void (*init)(void);
} config_menu_item_t;

static lv_obj_t * config_main_screen;

bool configlvgl_list_visible(void)
{
    return config_main_screen && lv_screen_active() == config_main_screen;
}

static lv_obj_t * unit_screen;
static lv_obj_t * speed_range_screen;
static lv_obj_t * language_screen;
static lv_obj_t * sound_screen;
static lv_obj_t * screen_setting_screen;
static lv_obj_t * attitude_zero_screen;
static lv_obj_t * fps_display_screen;
static lv_obj_t * battery_display_screen;
static lv_obj_t * wifi_screen, * ble_screen;
static void wifi_screen_init(void);
static void ble_screen_init(void);
static lv_obj_t * rotation_screen;
static lv_obj_t * theme_screen;
enum { MENU_THEME_OPTIONS = 4 };
static lv_obj_t * theme_cards[MENU_THEME_OPTIONS];
static lv_obj_t * theme_checks[MENU_THEME_OPTIONS];
static lv_obj_t * rotation_list;
static lv_obj_t * brightness_screen;
static lv_obj_t * brightness_slider;
static lv_obj_t * brightness_label;
static lv_obj_t * battery_display_list;
static lv_obj_t * attitude_fusion_screen;
static lv_obj_t * attitude_fusion_list;
static lv_obj_t * gyro_record_screen;
static lv_obj_t * gyro_record_button, * gyro_record_button_label;
static lv_obj_t * gyro_record_status_label, * gyro_record_details_label;
static lv_timer_t * gyro_record_timer;
static lv_obj_t * gyro_link_screen;
static lv_obj_t * gps_link_screen, * heading_screen, * heading_list, * track_screen;
static lv_obj_t * track_mode_list, * track_interval_slider, * track_interval_label;
static lv_obj_t * track_manual_button, * track_manual_label, * track_status_label, * track_hint_label;
static lv_timer_t * track_timer;
static lv_obj_t * gps_link_status_label;
static lv_obj_t * gps_link_info_label;
static lv_obj_t * gps_link_raw_label;
static lv_timer_t * gps_link_timer;

enum { AIR, SLOPE, DRIVE, POWER_AUDIO, MAP_AUDIO, GROUP_COUNT };
static lv_obj_t *alarm_pages[GROUP_COUNT], *controls[GROUP_COUNT][6];
static const int control_count[GROUP_COUNT]={3,3,6,3,2};
static lv_obj_t *drive_sliders[2];
static lv_obj_t * sd_browser_screen;
static lv_obj_t *limit_labels[CONFIG_SAVE_ITEM_COUNT];

static lv_obj_t * gyro_link_status_label;
static lv_obj_t * gyro_link_data_label;
static lv_obj_t * gyro_link_log_label;
static lv_timer_t * gyro_link_timer;

static lv_obj_t * attitude_angle_labels[3];
static lv_obj_t * attitude_zero_status;
static lv_timer_t * attitude_zero_timer;

static lv_obj_t * menu_list;
static lv_obj_t * menu_spacer;
static lv_obj_t * menu_buttons[MENU_ROW_COUNT];
static lv_obj_t * menu_text_labels[MENU_ROW_COUNT];
static bool menu_short_title[MENU_ROW_COUNT];
static lv_obj_t * pressure_input;
static lv_obj_t * sound_volume_slider;
static lv_obj_t * unit_speed_list;
static lv_obj_t * unit_altitude_list;
static lv_obj_t * speed_range_list;
static lv_obj_t * language_list;
static lv_obj_t * sound_beep_enable_list;
static lv_obj_t * fps_display_list;
static lv_obj_t * sound_volume_panel;
static lv_obj_t * sound_volume_value_label;

static bool pressure_input_editing = false;
static int selected_menu = 0;
/* -1 is the category overview; otherwise rows are the category's items. */
static int current_category = -1;
static int selected_category = 0;
static int category_selection[CONFIG_CATEGORY_COUNT];
static int selected_child_control = 0;
static bool menu_snap_animating = false;
static bool language_refresh_pending = false;
static int pending_snap_menu = -1;
static bool return_swipe_active = false;
static lv_point_t return_swipe_start;

typedef enum {
    CONFIG_ACTIVE_MAIN = 0,
    CONFIG_ACTIVE_UNIT,
    CONFIG_ACTIVE_SPEED_RANGE,
    CONFIG_ACTIVE_LANGUAGE,
    CONFIG_ACTIVE_SOUND,
    CONFIG_ACTIVE_PRESSURE,
    CONFIG_ACTIVE_ATTITUDE_ZERO,
    CONFIG_ACTIVE_ATTITUDE_FUSION,
    CONFIG_ACTIVE_FPS_DISPLAY,  /* 顺序必须和 menu_items 一致：CONFIG_ACTIVE_UNIT + 菜单序号 */
    CONFIG_ACTIVE_GYRO_LINK,
    CONFIG_ACTIVE_GPS_LINK,
    CONFIG_ACTIVE_HEADING,
    CONFIG_ACTIVE_TRACK,
    CONFIG_ACTIVE_ALARM,
    CONFIG_ACTIVE_SD_BROWSER,
    CONFIG_ACTIVE_GYRO_RECORD,
    CONFIG_ACTIVE_BATTERY_DISPLAY,
    CONFIG_ACTIVE_BRIGHTNESS,
    CONFIG_ACTIVE_ROTATION,
    CONFIG_ACTIVE_WIFI,
    CONFIG_ACTIVE_BLE,
    CONFIG_ACTIVE_STATUS,
    CONFIG_ACTIVE_OBD_LINK,
    CONFIG_ACTIVE_SLOPE, CONFIG_ACTIVE_DRIVE, CONFIG_ACTIVE_POWER_AUDIO, CONFIG_ACTIVE_MAP_AUDIO,
    CONFIG_ACTIVE_SOURCE, CONFIG_ACTIVE_PAGES, CONFIG_ACTIVE_THEME
} config_active_screen_t;

static config_active_screen_t active_config_screen = CONFIG_ACTIVE_MAIN;

static int alarm_group(void)
{
    if(active_config_screen==CONFIG_ACTIVE_ALARM) return AIR;
    if(active_config_screen>=CONFIG_ACTIVE_SLOPE && active_config_screen<=CONFIG_ACTIVE_MAP_AUDIO)
        return SLOPE + active_config_screen - CONFIG_ACTIVE_SLOPE;
    return -1;
}
static void unit_screen_init(void);
static void speed_range_screen_init(void);
static void language_screen_init(void);
static void sound_screen_init(void);
static void screen_setting_screen_init(void);
static void attitude_zero_screen_init(void);
static void fps_display_screen_init(void);
static void battery_display_screen_init(void);
static void brightness_screen_init(void);
static void rotation_screen_init(void);
static void theme_screen_init(void);
static void select_theme(int index);
static void apply_brightness(int value, bool commit);
static void attitude_fusion_screen_init(void);
static void gyro_link_screen_init(void);
static void gps_link_screen_init(void);
static void obd_link_screen_init(void);
static lv_obj_t *obd_link_screen;
static void heading_screen_init(void);
static lv_obj_t *source_screen, *source_list, *pages_screen, *checks[10];
static int check_count;
static void source_screen_init(void);
static void pages_screen_init(void);
static void track_screen_init(void);
static void track_screen_update(lv_timer_t * timer);

static void gyro_record_screen_init(void);
static void alarm_screen_init(void);
static void sd_browser_screen_init(void);
static void status_screen_init(void);
static lv_obj_t *status_screen;
static void update_menu_selection(void);
static void refresh_language_async(void * user_data);
static void update_sound_volume_label(uint8_t volume);
static void set_active_config_screen(config_active_screen_t screen);
static void show_menu_level(int category);
static void animate_menu_level(int category);
static void run_main_return_action(bool wait_release);
static void run_child_return_action(bool wait_release);

static config_menu_item_t menu_items[CONFIG_MENU_COUNT] = {
    {I18N_MENU_UNIT_SETTINGS, MENU_ICON_RULER, 0x9DD6FF, &unit_screen, unit_screen_init},
    {I18N_MENU_SPEED_RANGE, MENU_ICON_RANGE, 0xFFD77A, &speed_range_screen, speed_range_screen_init},
    {I18N_MENU_LANGUAGE_SETTINGS, LV_SYMBOL_KEYBOARD, 0x63FFAC, &language_screen, language_screen_init},
    {I18N_MENU_SOUND_SETTINGS, LV_SYMBOL_AUDIO, 0x74EAFF, &sound_screen, sound_screen_init},
    {I18N_MENU_PRESSURE_SETTINGS, LV_SYMBOL_IMAGE, 0xE2ACFF, &screen_setting_screen, screen_setting_screen_init},
    {I18N_MENU_ATTITUDE_ZERO, MENU_ICON_LEVEL, 0x61F7FF, &attitude_zero_screen, attitude_zero_screen_init},
    {I18N_MENU_ATTITUDE_FUSION, LV_SYMBOL_SHUFFLE, 0xB5C2FF, &attitude_fusion_screen, attitude_fusion_screen_init},
    {I18N_MENU_FPS_DISPLAY, LV_SYMBOL_EYE_OPEN, 0x82FFAE, &fps_display_screen, fps_display_screen_init},
    {I18N_MENU_GYRO_LINK, MENU_ICON_GYRO, 0xFF93CC, &gyro_link_screen, gyro_link_screen_init},
    {I18N_MENU_GPS_LINK, MENU_ICON_SATELLITE, 0xFFE477, &gps_link_screen, gps_link_screen_init},
    {I18N_MENU_HEADING_DISPLAY, LV_SYMBOL_GPS, 0x6DFFE4, &heading_screen, heading_screen_init},
    {I18N_MENU_TRACK_RECORDING, LV_SYMBOL_SAVE, 0x72FFBB, &track_screen, track_screen_init},
    {I18N_ALARM_AIR, MENU_ICON_AIRCRAFT, 0xFF928C, &alarm_pages[AIR], alarm_screen_init},
    {I18N_MENU_SD_BROWSER, LV_SYMBOL_DIRECTORY, 0xFFD565, &sd_browser_screen, sd_browser_screen_init},
    {I18N_MENU_GYRO_RECORD, LV_SYMBOL_SAVE, 0xFFA28A, &gyro_record_screen, gyro_record_screen_init},
    {I18N_MENU_BATTERY_DISPLAY, LV_SYMBOL_BATTERY_FULL, 0x69FFA4, &battery_display_screen, battery_display_screen_init},
    {I18N_MENU_BRIGHTNESS, MENU_ICON_BULB, 0xFFE478, &brightness_screen, brightness_screen_init},
    {I18N_MENU_ROTATION, LV_SYMBOL_REFRESH, 0x7FE8FF, &rotation_screen, rotation_screen_init},
    {I18N_MENU_WIFI, LV_SYMBOL_WIFI, 0x50F5FF, &wifi_screen, wifi_screen_init},
    {I18N_MENU_BLE, LV_SYMBOL_BLUETOOTH, 0xC6ACFF, &ble_screen, ble_screen_init},
    {I18N_MENU_STATUS, LV_SYMBOL_LIST, 0xFFD573, &status_screen, status_screen_init},
    {I18N_MENU_OBD_LINK, LV_SYMBOL_LIST, 0x88FFB9, &obd_link_screen, obd_link_screen_init},
    {I18N_ALARM_CAR, LV_SYMBOL_WARNING, 0xFFB670, &alarm_pages[SLOPE], alarm_screen_init},
    {I18N_ALARM_DRIVE, MENU_ICON_DRIVE, 0xC4ADFF, &alarm_pages[DRIVE], alarm_screen_init},
    {I18N_VOICE_SYSTEM, LV_SYMBOL_POWER, 0x77FFB5, &alarm_pages[POWER_AUDIO], alarm_screen_init},
    {I18N_VOICE_MAP, LV_SYMBOL_GPS, 0xFFE572, &alarm_pages[MAP_AUDIO], alarm_screen_init},
    {I18N_MENU_SPEED_SOURCE, LV_SYMBOL_GPS, 0x79D6FF, &source_screen, source_screen_init},
    {I18N_MENU_PAGES, LV_SYMBOL_LIST, 0x6DFFE4, &pages_screen, pages_screen_init},
    {I18N_MENU_THEME, LV_SYMBOL_TINT, 0xFF9AD8, &theme_screen, theme_screen_init},
};

typedef struct {
    config_menu_item_t menu;
    uint8_t count;
    /* Values are leaf IDs: CONFIG_ACTIVE_UNIT + item index. */
    config_active_screen_t items[MENU_ROW_COUNT];
} config_category_t;

static const config_category_t categories[CONFIG_CATEGORY_COUNT] = {
    {{I18N_MENU_SYSTEM, LV_SYMBOL_SETTINGS, 0x80FFBD, NULL, NULL},4,
     {CONFIG_ACTIVE_LANGUAGE, CONFIG_ACTIVE_WIFI, CONFIG_ACTIVE_BLE, CONFIG_ACTIVE_STATUS}},
    {{I18N_MENU_DISPLAY, "", 0x6EF6FF, NULL, NULL},
#if APP_BATTERY_ENABLED
     5,
#else
     4,
#endif
     {CONFIG_ACTIVE_BRIGHTNESS, CONFIG_ACTIVE_ROTATION, CONFIG_ACTIVE_THEME, CONFIG_ACTIVE_FPS_DISPLAY,
      CONFIG_ACTIVE_BATTERY_DISPLAY}},
    {{I18N_MENU_SOUND_SETTINGS, LV_SYMBOL_VOLUME_MAX, 0xFFA873, NULL, NULL}, 6,
     {CONFIG_ACTIVE_SOUND, CONFIG_ACTIVE_POWER_AUDIO, CONFIG_ACTIVE_ALARM, CONFIG_ACTIVE_SLOPE,
      CONFIG_ACTIVE_DRIVE, CONFIG_ACTIVE_MAP_AUDIO}},
    {{I18N_MENU_INSTRUMENTS, MENU_ICON_DIAL, 0xC2ADFF, NULL, NULL}, 6,
     {CONFIG_ACTIVE_UNIT, CONFIG_ACTIVE_SPEED_RANGE, CONFIG_ACTIVE_SOURCE, CONFIG_ACTIVE_PAGES, CONFIG_ACTIVE_PRESSURE, CONFIG_ACTIVE_HEADING}},
    {{I18N_MENU_SENSORS, LV_SYMBOL_REFRESH, 0xFF909C, NULL, NULL}, 5,
     {CONFIG_ACTIVE_ATTITUDE_ZERO, CONFIG_ACTIVE_ATTITUDE_FUSION, CONFIG_ACTIVE_GYRO_LINK, CONFIG_ACTIVE_GPS_LINK, CONFIG_ACTIVE_OBD_LINK}},
    {{I18N_MENU_RECORDS_FILES, LV_SYMBOL_DIRECTORY, 0xFFDE72, NULL, NULL}, 3,
     {CONFIG_ACTIVE_GYRO_RECORD, CONFIG_ACTIVE_TRACK, CONFIG_ACTIVE_SD_BROWSER}},
};

static int visible_menu_count(void)
{
    return current_category < 0 ? CONFIG_CATEGORY_COUNT : categories[current_category].count;
}

static const config_menu_item_t * visible_menu_item(int index)
{
    if(current_category < 0) return &categories[index].menu;
    return &menu_items[categories[current_category].items[index] - CONFIG_ACTIVE_UNIT];
}

const char *configlvgl_page_title(void)
{
    if(active_config_screen!=CONFIG_ACTIVE_MAIN)
        return i18n_get(menu_items[active_config_screen-CONFIG_ACTIVE_UNIT].title_id);
    return current_category<0 ? "root" : i18n_get(categories[current_category].menu.title_id);
}

static void set_obj_bg(lv_obj_t * obj, uint32_t color, uint8_t opa)
{
    lv_obj_set_style_bg_color(obj, lv_color_hex(color), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(obj, opa, LV_PART_MAIN | LV_STATE_DEFAULT);
}

static void prepare_config_root(lv_obj_t * screen)
{
    lv_obj_remove_flag(screen, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(screen, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_bg_color(screen, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(screen, 0, 0);
    lv_obj_set_style_pad_all(screen, 0, 0);
}

static void set_label_font(lv_obj_t * label, uint32_t color)
{
    lv_obj_set_style_text_font(label, config_font(), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(label, lv_color_hex(color), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_opa(label, 255, LV_PART_MAIN | LV_STATE_DEFAULT);
}

static lv_obj_t * create_label(lv_obj_t * parent, const char * text, uint32_t color)
{
    lv_obj_t * label = lv_label_create(parent);
    lv_label_set_text(label, text);
    lv_obj_set_width(label, lv_pct(100));
    lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_SCROLL_CIRCULAR);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    set_label_font(label, color);
    lv_obj_center(label);
    return label;
}

// Keep the original NVS IDs even when options are removed from the picker.
typedef struct {
    i18n_text_id_t name;
    uint32_t selected, idle, accent;
    uint8_t saved_id;
} menu_palette_t;

static const menu_palette_t palettes[] = {
    {I18N_THEME_CYAN,   0x005365, 0x102F37, 0x38E9FA, 0},
    {I18N_THEME_ORANGE, 0x77330B, 0x391F10, 0xFF8C38, 2},
    {I18N_THEME_WHITE,  0xFFFFFF, 0xCBD4DE, 0x50647C, 4},
    {I18N_THEME_CLEAR,  0x303439, 0x222529, 0x595F66, 5},
};
_Static_assert(sizeof(palettes) / sizeof(palettes[0]) == MENU_THEME_OPTIONS, "Check theme indices");

static int theme_index(void)
{
    uint8_t saved = config_save_get(CONFIG_SAVE_MENU_THEME);
    for(int i = 0; i < MENU_THEME_OPTIONS; ++i)
        if(palettes[i].saved_id == saved) return i;
    return 0; // Retired yellow and pink settings use cyan.
}

static uint32_t menu_background(void)
{
    return palettes[theme_index()].name == I18N_THEME_CLEAR ? 0x141619 : CONFIG_MAIN_BG_COLOR;
}

static void update_menu_colors(int index)
{
    lv_obj_t *btn = menu_buttons[index];
    const menu_palette_t *p = &palettes[theme_index()];
    bool active = index == selected_menu;
    lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(btn, lv_color_hex(active ? p->selected : p->idle), 0);
    lv_obj_set_style_border_width(btn, active && p->name != I18N_THEME_CLEAR ? 2 : 1, 0);
    lv_obj_set_style_border_color(btn, lv_color_hex(active ? p->accent : p->selected), 0);
}

// Reuse alpha masks across colours. Each visible row has at most 13 sizes,
// allocated on demand in PSRAM. A level change can reuse the same storage.
enum { ICON_MIN = 38, ICON_MAX = 62, ICON_STEPS = (ICON_MAX - ICON_MIN) / 2 + 1 };
typedef struct {
    lv_draw_buf_t mask;
    uint32_t code;
} menu_icon_cache_t;

static int menu_icon_size(int height)
{
    return LV_CLAMP(ICON_MIN, 2 * ((height * 55 + 100) / 200), ICON_MAX);
}

static int menu_title_x(int height)
{
    return 18 + height * 3 / 4;
}

// The custom glyphs use U+E000, the built-in LVGL symbols use U+Fxxx.
static const lv_font_t *menu_icon_font(const char *symbol, const lv_font_t *standard)
{
    return (uint8_t)symbol[0] == 0xee ? &menu_symbols : standard;
}

static const lv_draw_buf_t *menu_icon_mask(int row, const char *symbol, int size)
{
    static UI_BSS menu_icon_cache_t cache[CONFIG_CATEGORY_COUNT][ICON_STEPS];
    const uint8_t *s = (const uint8_t *)symbol;
    if(row >= CONFIG_CATEGORY_COUNT || (s[0] & 0xF0) != 0xE0 || !s[1] || !s[2]) return NULL;
    uint32_t code = ((s[0] & 15) << 12) | ((s[1] & 63) << 6) | (s[2] & 63);
    menu_icon_cache_t *entry = &cache[row][(size - ICON_MIN) / 2];
    if(entry->code == code) return &entry->mask;

    // Decode only on a cache miss. All menu symbols fit in 64 x 52.
    static UI_BSS uint32_t scratch[64 * 52 / 4];
    lv_font_glyph_dsc_t glyph;
    if(!lv_font_get_glyph_dsc(menu_icon_font(symbol, &lv_font_montserrat_48), &glyph, code, 0)) return NULL;
    int w = glyph.box_w, h = glyph.box_h;
    lv_draw_buf_t src;
    bool ok = w > 1 && h > 1 &&
        lv_draw_buf_init(&src, w, h, LV_COLOR_FORMAT_A8, 0, scratch, sizeof(scratch)) == LV_RESULT_OK &&
        lv_font_get_glyph_bitmap(&glyph, &src) == &src;
    lv_font_glyph_release_draw_data(&glyph);
    if(!ok) return NULL;

    int max_w = size * 4 / 3;
    int width = LV_MIN(max_w, (size * w + h / 2) / h);
    uint32_t bytes = lv_draw_buf_width_to_stride(max_w, LV_COLOR_FORMAT_A8) * size;
    uint8_t *buf = entry->mask.data;
    if(!buf) buf = heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if(!buf) return NULL;
    lv_draw_buf_init(&entry->mask, width, size, LV_COLOR_FORMAT_A8, 0, buf, bytes);

    // Bilinear resampling, with column coordinates shared by all scanlines.
    uint16_t columns[ICON_MAX * 4 / 3];
    for(int x = 0; x < width; x++) columns[x] = x * (w - 1) * 256 / (width - 1);
    for(int y = 0; y < size; y++) {
        int v = y * (h - 1) * 256 / (size - 1);
        const uint8_t *top = src.data + (v >> 8) * src.header.stride;
        const uint8_t *bottom = y == size - 1 ? top : top + src.header.stride;
        int fy = v & 255;
        uint8_t *dst = buf + y * entry->mask.header.stride;
        for(int x = 0; x < width; x++) {
            int i = columns[x] >> 8, fx = columns[x] & 255;
            int j = i + (x < width - 1);
            int a = top[i] * (256 - fx) + top[j] * fx;
            int b = bottom[i] * (256 - fx) + bottom[j] * fx;
            dst[x] = (a * (256 - fy) + b * fy + 32768) >> 16;
        }
    }
    entry->code = code;
    return &entry->mask;
}

static void draw_menu_icon(lv_event_t *event)
{
    int index = (int)(intptr_t)lv_event_get_user_data(event);
    if(index >= visible_menu_count()) return;
    const config_menu_item_t *item = visible_menu_item(index);
    lv_layer_t *layer = lv_event_get_layer(event);
    lv_area_t card;
    lv_obj_get_coords(menu_buttons[index], &card);
    int height = lv_area_get_height(&card);
    int size = menu_icon_size(height);
    int cx = card.x1 + menu_title_x(height) / 2;
    int cy = card.y1 + height / 2;
    lv_color_t ink = lv_color_hex(item->icon_color);
    if(palettes[theme_index()].name == I18N_THEME_WHITE)
        ink = lv_color_darken(ink, 150);
    lv_area_t area = {cx - size/2, cy - size/2, cx + size/2 - 1, cy + size/2 - 1};
    if(item->title_id == I18N_MENU_DISPLAY) {
        lv_draw_rect_dsc_t ring;
        lv_draw_rect_dsc_init(&ring);
        ring.radius = LV_RADIUS_CIRCLE;
        ring.bg_opa = LV_OPA_TRANSP;
        ring.border_width = size / 12;
        ring.border_color = ink;
        lv_draw_rect(layer, &ring, &area);
        lv_area_increase(&area, -size/5, -size/5);
        ring.bg_opa = LV_OPA_COVER;
        ring.bg_color = ink;
        ring.border_width = 0;
        lv_draw_rect(layer, &ring, &area);
        return;
    }
    const lv_draw_buf_t *mask = menu_icon_mask(index, item->icon, size);
    if(mask) {
        lv_draw_image_dsc_t img;
        lv_draw_image_dsc_init(&img);
        img.src = mask;
        img.recolor = ink;
        area.x1 = cx - mask->header.w / 2;
        area.x2 = area.x1 + mask->header.w - 1;
        lv_draw_image(layer, &img, &area);
    } else {
        // Preserve an unscaled symbol if PSRAM is exhausted.
        lv_draw_label_dsc_t label;
        lv_draw_label_dsc_init(&label);
        label.font = menu_icon_font(item->icon, &lv_font_montserrat_40);
        label.text = item->icon;
        label.color = ink;
        label.align = LV_TEXT_ALIGN_CENTER;
        area = (lv_area_t){cx-32, cy-label.font->line_height/2, cx+31, card.y2};
        lv_draw_label(layer, &label, &area);
    }
}

// Paint the background, face and outline together. In the RGB565 software
// renderer this avoids several passes over the same external RAM.
static void menu_span(uint16_t *dst, int n, uint16_t color)
{
    if(n <= 0) return;
    if((uintptr_t)dst & 2) { *dst++ = color; n--; }
    typedef uint32_t __attribute__((may_alias)) pixel_pair_t;
    pixel_pair_t *words = (pixel_pair_t *)dst;
    uint32_t pair = color * 0x10001u;
    while(n >= 8) {
        words[0] = words[1] = words[2] = words[3] = pair;
        words += 4;
        n -= 8;
    }
    dst = (uint16_t *)words;
    while(n-- > 0) *dst++ = color;
}

// Subpixel inset at the centre of this scanline, in 1/256 pixels.
static int corner_inset(int radius, int y)
{
    if(y >= radius) return 0;
    float d = radius - y - 0.5f;
    return (int)((radius - sqrtf(radius * radius - d * d)) * 256);
}

static bool menu_painted;
static void menu_card_draw(lv_event_t *event)
{
    if(menu_painted) {
        lv_event_stop_processing(event);
        draw_menu_icon(event);
    }
}

static void menu_background_draw(lv_event_t *event)
{
    lv_layer_t *layer = lv_event_get_layer(event);
    menu_painted = false;
    const lv_area_t clip = layer->_clip_area;
    // Only intercept an opaque, untransformed list at the start of a
    // software draw. Leave snapshots with other formats to LVGL.
    if(!layer->draw_buf || layer->color_format != LV_COLOR_FORMAT_RGB565 ||
       layer->parent) return;
    if(layer->draw_task_head) {
        lv_draw_dispatch_layer(lv_display_get_default(), layer);
        if(layer->draw_task_head) return;
    }
    lv_event_stop_processing(event);
    menu_painted = true;
    const menu_palette_t *p = &palettes[theme_index()];
    uint16_t bg = lv_color_to_u16(lv_color_hex(menu_background()));
    int width = lv_area_get_width(&clip);
    int next = 0;
    lv_area_t card = {0,0,0,clip.y1-1};
    int radius = 0, edge = 0;
    uint16_t face = bg, line = bg;
    for(int y = clip.y1; y <= clip.y2; y++) {
        while(y > card.y2 && next < visible_menu_count()) {
            lv_obj_t *btn = menu_buttons[next];
            bool active = next++ == selected_menu;
            lv_obj_get_coords(btn, &card);
            radius = lv_obj_get_style_radius(btn, 0);
            edge = active && p->name != I18N_THEME_CLEAR ? 2 : 1;
            face = lv_color_to_u16(lv_color_hex(active ? p->selected : p->idle));
            line = lv_color_to_u16(lv_color_hex(active ? p->accent : p->selected));
        }
        uint16_t *dst = lv_draw_buf_goto_xy(layer->draw_buf, clip.x1 - layer->buf_area.x1,
                                           y - layer->buf_area.y1);
        if(y < card.y1 || y > card.y2 || card.x2 < clip.x1 || card.x1 > clip.x2) {
            menu_span(dst, width, bg);
            continue;
        }
        uint16_t scratch[CONFIG_SCREEN_W];
        bool cut = card.x1 < clip.x1 || card.x2 > clip.x2;
        uint16_t *row = cut ? scratch : dst;
        int x0 = cut ? LV_MIN(card.x1, clip.x1) : clip.x1;
        int span = cut ? LV_MAX(card.x2, clip.x2) - x0 + 1 : width;
        int dy = LV_MIN(y - card.y1, card.y2 - y);
        int outer = corner_inset(radius, dy);
        int inner = dy < edge ? outer : 256 * edge + corner_inset(radius-edge, dy-edge);
        int l = card.x1 - x0, r = card.x2 - x0;
        int a = outer >> 8, b = inner >> 8;
        menu_span(row, l+a, bg);
        menu_span(row+r-a+1, span-r+a-1, bg);
        if(dy < edge) menu_span(row+l+a, r-l+1-2*a, line);
        else {
            menu_span(row+l+a, b-a, line);
            menu_span(row+r-b+1, b-a, line);
            menu_span(row+l+b, r-l+1-2*b, face);
            if(inner & 255) row[l+b] = row[r-b] = lv_color_16_16_mix(line, face, inner & 255);
        }
        if(outer & 255) row[l+a] = row[r-a] = lv_color_16_16_mix(bg, line, outer & 255);
        if(cut) memcpy(dst, row + clip.x1 - x0, width * sizeof(*dst));
    }
}

static void menu_card_cover(lv_event_t *e)
{
    lv_event_set_cover_res(e, LV_COVER_RES_NOT_COVER);
}

// Cache only short, static titles against their two possible face colors.
// Marquees and partially clipped text keep the standard LVGL path.
typedef struct {
    uint16_t *pixels;
    int width, height, theme;
} title_bitmap_t;
static title_bitmap_t title_bitmaps[MENU_ROW_COUNT][2];

static void menu_title_draw(lv_event_t *e)
{
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    if(!menu_painted || !menu_short_title[i]) return;
    lv_layer_t *layer = lv_event_get_layer(e);
    lv_area_t a;
    lv_obj_get_coords(menu_text_labels[i], &a);
    const lv_area_t *clip = &layer->_clip_area;
    if(a.x1 < clip->x1 || a.x2 > clip->x2 || a.y1 < clip->y1 || a.y2 > clip->y2) return;
    int w = lv_area_get_width(&a), h = lv_area_get_height(&a);
    if(w <= 0 || h <= 0 || w > CONFIG_MENU_INACTIVE_W || h > CONFIG_MENU_INACTIVE_H) return;
    title_bitmap_t *b = &title_bitmaps[i][i == selected_menu];
    int theme = theme_index();
    bool hit = b->width == w && b->height == h && b->theme == theme;
    bool before = lv_event_get_code(e) == LV_EVENT_DRAW_MAIN;
    if(before != hit) return;
    if(layer->draw_task_head) {
        lv_draw_dispatch_layer(lv_display_get_default(), layer);
        if(layer->draw_task_head) return;
    }
    if(before) lv_event_stop_processing(e);
    else {
        uint16_t *pixels = heap_caps_realloc(b->pixels, w*h*2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if(!pixels) return;
        *b = (title_bitmap_t){pixels, w, h, theme};
    }
    for(int y = 0; y < h; y++) {
        void *row = lv_draw_buf_goto_xy(layer->draw_buf, a.x1-layer->buf_area.x1,
                                        a.y1+y-layer->buf_area.y1);
        if(before) memcpy(row, b->pixels + w*y, w*2);
        else memcpy(b->pixels + w*y, row, w*2);
    }
}

static void apply_menu_style(int index)
{
    lv_obj_t * btn = menu_buttons[index];
    bool active = (index == selected_menu);
    int width = active ? CONFIG_MENU_ACTIVE_W : CONFIG_MENU_INACTIVE_W;
    int height = active ? CONFIG_MENU_ACTIVE_H : CONFIG_MENU_INACTIVE_H;
    lv_obj_set_size(btn, width, height);
    lv_obj_set_x(btn, (CONFIG_MENU_VIEW_W - width) / 2);
    lv_obj_set_y(btn, CONFIG_MENU_CENTER_Y + index * CONFIG_MENU_GAP - height / 2);
    lv_obj_set_style_radius(btn, active ? 34 : 26, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_all(btn, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    update_menu_colors(index);
    lv_obj_set_style_bg_grad_dir(btn, LV_GRAD_DIR_NONE, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_opa(btn, LV_OPA_COVER, LV_PART_MAIN | LV_STATE_DEFAULT);
    // Selection is indicated by size and color without a blurred shadow.
    lv_obj_set_style_shadow_width(btn, 0, LV_PART_MAIN | LV_STATE_DEFAULT);

    bool light = palettes[theme_index()].name == I18N_THEME_WHITE;
    lv_obj_t * label = menu_text_labels[index];
    lv_obj_set_style_text_font(label, config_font(), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(label, lv_color_hex(light ? 0x101C2B : 0xFFFFFF), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_opa(label, 255, LV_PART_MAIN | LV_STATE_DEFAULT);
    int label_x = menu_title_x(height);
    lv_obj_set_width(label, menu_short_title[index] ? LV_SIZE_CONTENT : width - label_x - 10);
    lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_SCROLL_CIRCULAR);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_LEFT, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_align(label, LV_ALIGN_LEFT_MID, label_x, 0);
}

static void menu_scroll_anim_cb(void * obj, int32_t y)
{
    lv_obj_t * menu = (lv_obj_t *)obj;
    // LV_EVENT_SCROLL already updates the selection.
    lv_obj_scroll_by_raw(menu, 0, lv_obj_get_scroll_y(menu) - y);
}

static void menu_scroll_anim_completed_cb(lv_anim_t * anim)
{
    (void)anim;
    menu_snap_animating = false;
    if(pending_snap_menu >= 0) {
        pending_snap_menu = -1;
        update_menu_selection();
    }
}

static int get_nearest_menu_index(void)
{
    int scroll_y = lv_obj_get_scroll_y(menu_list);
    int nearest = 0;
    int best = 0x7fffffff;

    for(int i = 0; i < visible_menu_count(); i++) {
        int target = i * CONFIG_MENU_GAP;
        int diff = scroll_y > target ? scroll_y - target : target - scroll_y;
        if(diff < best) {
            best = diff;
            nearest = i;
        }
    }

    return nearest;
}

static void set_menu_selection(int index, bool force)
{
    if(index < 0) index = 0;
    if(index >= visible_menu_count()) index = visible_menu_count() - 1;
    if(!force && selected_menu == index) {
        return;
    }

    int previous = selected_menu;
    selected_menu = index;
    if(force || previous < 0 || previous >= visible_menu_count()) {
        for(int i = 0; i < visible_menu_count(); i++) {
            apply_menu_style(i);
        }
        return;
    }
    /* 滚动中选中项变化时只重设前后两个按钮的样式，其余按钮样式没变，不必全部重算布局。 */
    // Geometry follows the finger below. Do not briefly force both rows
    // to their endpoint sizes or restart the label animations here.
    update_menu_colors(previous);
    update_menu_colors(index);
    // Pointer scrolling includes momentum. Keys and tap-to-centre already
    // have their own click, and restoring a menu must stay silent.
    if(!menu_snap_animating && lv_obj_is_scrolling(menu_list)) audio_menu_tick();
}

// Size and label position follow distance to the centre. A change of
// selection must not move each side of the card abruptly in a single frame.
static void update_menu_selection(void)
{
    int y = lv_obj_get_scroll_y(menu_list);
    set_menu_selection(get_nearest_menu_index(), false);
    for(int i = 0; i < visible_menu_count(); ++i) {
        int d = LV_ABS(y - i * CONFIG_MENU_GAP);
        int t = LV_MAX(0, CONFIG_MENU_GAP - d);
        int w = CONFIG_MENU_INACTIVE_W + (CONFIG_MENU_ACTIVE_W - CONFIG_MENU_INACTIVE_W) * t / CONFIG_MENU_GAP;
        int h = CONFIG_MENU_INACTIVE_H + (CONFIG_MENU_ACTIVE_H - CONFIG_MENU_INACTIVE_H) * t / CONFIG_MENU_GAP;
        lv_obj_t *btn = menu_buttons[i];
        if(lv_obj_get_style_width(btn, LV_PART_MAIN) == w &&
           lv_obj_get_style_height(btn, LV_PART_MAIN) == h) continue;
        lv_obj_set_size(btn, w, h);
        lv_obj_set_pos(btn, (CONFIG_MENU_VIEW_W - w) / 2, CONFIG_MENU_CENTER_Y + i * CONFIG_MENU_GAP - h / 2);
        lv_obj_set_style_radius(btn, 26 + 8 * t / CONFIG_MENU_GAP, 0);
        int x = menu_title_x(h);
        if(!menu_short_title[i]) lv_obj_set_width(menu_text_labels[i], w - x - 10);
        lv_obj_set_x(menu_text_labels[i], x);
    }
}

static void scroll_menu_to(int index, lv_anim_enable_t anim)
{
    if(index < 0) index = 0;
    if(index >= visible_menu_count()) index = visible_menu_count() - 1;
    int target_y = index * CONFIG_MENU_GAP;
    int current_y = lv_obj_get_scroll_y(menu_list);

    lv_anim_delete(menu_list, menu_scroll_anim_cb);

    if(anim == LV_ANIM_OFF) {
        menu_snap_animating = false;
        pending_snap_menu = -1;
        set_menu_selection(index, true);
        lv_obj_scroll_to_y(menu_list, target_y, LV_ANIM_OFF);
        return;
    }

    if(current_y == target_y) {
        menu_snap_animating = false;
        pending_snap_menu = -1;
        set_menu_selection(index, true);
        return;
    }

    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, menu_list);
    lv_anim_set_values(&a, current_y, target_y);
    int distance = current_y > target_y ? current_y - target_y : target_y - current_y;
    int duration = CONFIG_MENU_ANIM_MS + distance / 8;
    if(duration > CONFIG_MENU_ANIM_MAX_MS) {
        duration = CONFIG_MENU_ANIM_MAX_MS;
    }
    lv_anim_set_duration(&a, duration);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    lv_anim_set_exec_cb(&a, menu_scroll_anim_cb);
    lv_anim_set_completed_cb(&a, menu_scroll_anim_completed_cb);
    menu_snap_animating = true;
    pending_snap_menu = index;
    lv_anim_start(&a);
}

static void top_down_return_event(lv_event_t * e)
{
    lv_event_code_t code = lv_event_get_code(e);

    if(code == LV_EVENT_GESTURE && lv_indev_get_gesture_dir(lv_indev_active()) == LV_DIR_BOTTOM) {
        lv_event_stop_bubbling(e);
        if(active_config_screen == CONFIG_ACTIVE_MAIN) run_main_return_action(true);
        else run_child_return_action(true);
    }
}

static int32_t abs_i32(int32_t value)
{
    return value < 0 ? -value : value;
}

static void run_main_return_action(bool wait_release)
{
    audio_beep_play();
    lvgl_ignore_gfx_gesture_until_release();
    if(wait_release) {
        lv_indev_wait_release(lv_indev_active());
    }
    if(current_category >= 0) animate_menu_level(-1);
    else show_gesture();
}

static void run_child_return_action(bool wait_release)
{
    audio_beep_play();
    lvgl_ignore_gfx_gesture_until_release();
    if(wait_release) {
        lv_indev_wait_release(lv_indev_active());
    }
    return_swipe_active = false;
    if((active_config_screen == CONFIG_ACTIVE_WIFI || active_config_screen == CONFIG_ACTIVE_BLE) && radio_ui_back()) return;
    lvgl_menu_slide_begin(true);
    set_active_config_screen(CONFIG_ACTIVE_MAIN);
    lv_screen_load(config_main_screen);
    scroll_menu_to(selected_menu, LV_ANIM_OFF);
}

static bool return_swipe_release_detected(void)
{
    if(!return_swipe_active) {
        return false;
    }

    lv_point_t point;
    lv_indev_get_point(lv_indev_active(), &point);
    return_swipe_active = false;

    int32_t dx = point.x - return_swipe_start.x;
    int32_t dy = point.y - return_swipe_start.y;
    return abs_i32(dx) >= CONFIG_RETURN_SWIPE_MIN && abs_i32(dx) > abs_i32(dy);
}

static bool horizontal_gesture_detected(void)
{
    lv_dir_t dir = lv_indev_get_gesture_dir(lv_indev_active());
    return dir == LV_DIR_RIGHT || dir == LV_DIR_LEFT;
}

static void left_right_return_event(lv_event_t * e)
{
    lv_event_code_t code = lv_event_get_code(e);

    if(code == LV_EVENT_PRESSED) {
        lv_indev_get_point(lv_indev_active(), &return_swipe_start);
        return_swipe_active = true;
    }
    else if(code == LV_EVENT_GESTURE && horizontal_gesture_detected()) {
        lv_event_stop_bubbling(e);
        return_swipe_active = false;
        run_child_return_action(true);
    }
    else if((code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) && return_swipe_release_detected()) {
        lv_event_stop_bubbling(e);
        run_child_return_action(false);
    }
}

static void main_right_return_event(lv_event_t * e)
{
    lv_event_code_t code = lv_event_get_code(e);

    if(code == LV_EVENT_PRESSED) {
        lv_indev_get_point(lv_indev_active(), &return_swipe_start);
        return_swipe_active = true;
    }
    else if(code == LV_EVENT_GESTURE && horizontal_gesture_detected()) {
        lv_event_stop_bubbling(e);
        return_swipe_active = false;
        run_main_return_action(true);
    }
    else if((code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) && return_swipe_release_detected()) {
        lv_event_stop_bubbling(e);
        run_main_return_action(false);
    }
}

static lv_obj_t * add_top_return_hotspot(lv_obj_t * screen)
{
    lv_obj_t * hotspot = lv_obj_create(screen);
    lv_obj_remove_style_all(hotspot);
    lv_obj_set_size(hotspot, CONFIG_SCREEN_W, CONFIG_TOP_HOTSPOT);
    lv_obj_align(hotspot, LV_ALIGN_TOP_MID, 0, 0);
    lv_obj_add_flag(hotspot, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(hotspot, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(hotspot, top_down_return_event, LV_EVENT_ALL, NULL);
    return hotspot;
}

static void add_left_return_hotspot(lv_obj_t * screen)
{
    lv_obj_t * hotspot = lv_obj_create(screen);
    lv_obj_remove_style_all(hotspot);
    lv_obj_set_size(hotspot, CONFIG_LEFT_HOTSPOT_W, CONFIG_SCREEN_H - CONFIG_TOP_HOTSPOT);
    lv_obj_align(hotspot, LV_ALIGN_BOTTOM_LEFT, 0, 0);
    lv_obj_add_flag(hotspot, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(hotspot, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(hotspot, left_right_return_event, LV_EVENT_ALL, NULL);
    lv_obj_move_foreground(hotspot);
}

static void add_physical_left_return_hotspot(lv_obj_t * screen, lv_event_cb_t event_cb)
{
    lv_obj_t * hotspot = lv_obj_create(screen);
    lv_obj_remove_style_all(hotspot);
    lv_obj_set_size(hotspot, CONFIG_LEFT_HOTSPOT_W, SCREEN_H);
    lv_obj_align(hotspot, LV_ALIGN_LEFT_MID, 0, 0);
    lv_obj_add_flag(hotspot, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(hotspot, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(hotspot, event_cb, LV_EVENT_ALL, NULL);
    lv_obj_move_foreground(hotspot);
}

static void enable_child_gesture_bubble(lv_obj_t * obj)
{
    uint32_t child_count = lv_obj_get_child_count(obj);
    for(uint32_t i = 0; i < child_count; i++) {
        lv_obj_t * child = lv_obj_get_child(obj, i);
        lv_obj_add_flag(child, LV_OBJ_FLAG_EVENT_BUBBLE);
        lv_obj_add_flag(child, LV_OBJ_FLAG_GESTURE_BUBBLE);
        enable_child_gesture_bubble(child);
    }
}

static void enable_screen_right_return(lv_obj_t * screen)
{
    enable_child_gesture_bubble(screen);
    lv_obj_add_event_cb(screen, left_right_return_event, LV_EVENT_ALL, NULL);
}

static lv_obj_t *create_radio_screen(bool ble)
{
    lv_obj_t *screen=radio_ui_create(ble);
    lv_obj_add_event_cb(screen,left_right_return_event,LV_EVENT_ALL,NULL);
    return screen;
}

static void wifi_screen_init(void) { wifi_screen=create_radio_screen(false); }
static void ble_screen_init(void) { ble_screen=create_radio_screen(true); }

void configlvgl_radio_content_ready(lv_obj_t *screen)
{
    // Recreate the top swipe area after changing the list or keyboard.
    // Bubble horizontal swipes without putting an overlay over the keys.
    add_top_return_hotspot(screen);
    enable_child_gesture_bubble(screen);
}

// LVGL moves all children before LV_EVENT_SCROLL, then invalidates the
// entire viewport. Keep the last painted positions, even across several
// touch samples in one frame. Layout invalidates resized cards separately.
static int painted_scroll_y;
static bool scroll_damage_pending;

static void remember_scroll_y(lv_event_t *e)
{
    painted_scroll_y = lv_obj_get_scroll_y(lv_event_get_target(e));
    scroll_damage_pending = false;
}

void configlvgl_limit_scroll_damage(lv_area_t *area)
{
    if(!scroll_damage_pending || !configlvgl_list_visible()) return;
    lv_area_t view;
    lv_obj_get_coords(menu_list, &view);
    if(area->x1 != view.x1 || area->x2 != view.x2 ||
       area->y1 != view.y1 || area->y2 != view.y2) return;
    scroll_damage_pending = false;
    int dy = lv_obj_get_scroll_y(menu_list) - painted_scroll_y;
    if(!dy || LV_ABS(dy) >= CONFIG_MENU_GAP - CONFIG_MENU_ACTIVE_H) return;

    bool first = true;
    for(int i = 0; i < visible_menu_count(); ++i) {
        lv_area_t band;
        lv_obj_get_coords(menu_buttons[i], &band);
        band.y1 = LV_MAX(view.y1, band.y1 + LV_MIN(0, dy));
        band.y2 = LV_MIN(view.y2, band.y2 + LV_MAX(0, dy));
        if(band.y1 > band.y2) continue;
        if(first) {
            *area = band;
            first = false;
        } else {
            lv_obj_invalidate_area(menu_list, &band);
        }
    }
}

static void main_scroll_event(lv_event_t * e)
{
    if(lv_event_get_target(e) != menu_list) return;
    lv_event_code_t code = lv_event_get_code(e);

    if(code == LV_EVENT_SCROLL_BEGIN) {
        lv_anim_delete(menu_list, menu_scroll_anim_cb);
        menu_snap_animating = false;
        pending_snap_menu = -1;
        return;
    }

    if(code == LV_EVENT_SCROLL) {
        // Preserve the full drag distance, including coalesced touch samples.
        update_menu_selection();
        scroll_damage_pending = true;
        return;
    }

    if(code == LV_EVENT_SCROLL_END && !menu_snap_animating) {
        int nearest = get_nearest_menu_index();
        int target_y = nearest * CONFIG_MENU_GAP;
        int scroll_y = lv_obj_get_scroll_y(menu_list);
        int diff = scroll_y > target_y ? scroll_y - target_y : target_y - scroll_y;
        if(diff > 2) {
            scroll_menu_to(nearest, LV_ANIM_ON);
        }
        else {
            update_menu_selection();
        }
    }
}

static void open_selected_menu(void)
{
    /* A key confirm during snapping opens the highlighted destination. */
    if(pending_snap_menu >= 0) scroll_menu_to(pending_snap_menu, LV_ANIM_OFF);
    if(current_category < 0) {
        animate_menu_level(selected_menu);
        return;
    }
    const config_menu_item_t * item = visible_menu_item(selected_menu);
    lv_obj_t ** target = item->screen;
    if(*target == NULL) {
        item->init();
    }
    lvgl_menu_slide_begin(false);
    set_active_config_screen(categories[current_category].items[selected_menu]);
    lv_screen_load(*target);
}

static void main_menu_click_event(lv_event_t * e)
{
    if(lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }

    audio_beep_play();
    int index = (int)(intptr_t)lv_event_get_user_data(e);
    if(index != selected_menu || pending_snap_menu >= 0) {
        scroll_menu_to(index, LV_ANIM_ON);
        return;
    }
    scroll_menu_to(index, LV_ANIM_OFF);
    open_selected_menu();
}

static lv_obj_t * create_option_label(lv_obj_t * parent, const char * text, int x, int y)
{
    lv_obj_t * box = lv_obj_create(parent);
    lv_obj_remove_style_all(box);
    lv_obj_set_size(box, CONFIG_SUB_LABEL_W, CONFIG_SUB_LABEL_H);
    lv_obj_set_pos(box, x, y);
    lv_obj_set_style_radius(box, 12, LV_PART_MAIN | LV_STATE_DEFAULT);
    set_obj_bg(box, CONFIG_SUB_LABEL_BG_COLOR, CONFIG_SUB_LABEL_BG_OPA);
    lv_obj_set_style_border_width(box, 2, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_color(box, lv_color_hex(0x2D58A6), LV_PART_MAIN | LV_STATE_DEFAULT);
    create_label(box, text, 0xFFFFFF);
    return box;
}

static void apply_option_list_style(lv_obj_t * list, int selected)
{
    int option_count = (int)lv_obj_get_child_count(list);
    for(int i = 0; i < option_count; i++) {
        lv_obj_t * item = lv_obj_get_child(list, i);
        bool active = (i == selected);
        int width = active ? CONFIG_SUB_OPTION_ACTIVE_W : CONFIG_SUB_OPTION_INACTIVE_W;
        int height = active ? CONFIG_SUB_OPTION_ACTIVE_H : CONFIG_SUB_OPTION_INACTIVE_H;
        lv_obj_set_size(item, width, height);
        lv_obj_set_pos(item,
                       (CONFIG_SUB_OPTION_SLOT_W - width) / 2,
                       i * (CONFIG_SUB_OPTION_SLOT_H + CONFIG_SUB_OPTION_GAP)
                       + (CONFIG_SUB_OPTION_SLOT_H - height) / 2);
        set_obj_bg(item,
                   active ? CONFIG_SUB_OPTION_ACTIVE_BG_COLOR : CONFIG_SUB_OPTION_INACTIVE_BG_COLOR,
                   active ? CONFIG_SUB_OPTION_ACTIVE_BG_OPA : CONFIG_SUB_OPTION_INACTIVE_BG_OPA);
        lv_obj_set_style_border_width(item, active ? 2 : 0, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_border_color(item, lv_color_hex(0xE9FFFF), LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_border_opa(item, active ? 230 : 0, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_shadow_width(item, active ? 10 : 0, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_shadow_color(item, lv_color_hex(CONFIG_SUB_OPTION_ACTIVE_BG_COLOR), LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_shadow_opa(item, active ? 90 : 0, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_text_opa(lv_obj_get_child(item, 0), active ? 255 : 150, LV_PART_MAIN | LV_STATE_DEFAULT);
    }
}

static void set_option_value(lv_obj_t * list, config_save_item_t config_item, uint8_t value);

static void option_item_event(lv_event_t * e)
{
    if(lv_event_get_code(e) != LV_EVENT_CLICKED) {
        return;
    }

    audio_beep_play();
    lv_obj_t * item = lv_event_get_target(e);
    lv_obj_t * list = lv_obj_get_parent(item);
    intptr_t event_data = (intptr_t)lv_event_get_user_data(e);
    config_save_item_t config_item = (config_save_item_t)(event_data >> 8);
    uint8_t selected = (uint8_t)(event_data & 0xff);
    uint8_t previous = config_save_get(config_item);
    set_option_value(list, config_item, selected);
    if(config_item == CONFIG_SAVE_TRACK_MODE && previous != config_save_get(config_item)){
        track_recorder_set_manual(false);
        track_screen_update(NULL);
    }
}

static lv_obj_t * create_option_item(lv_obj_t * parent, const char * text, int y,
                                     config_save_item_t config_item, int index)
{
    lv_obj_t * item = lv_button_create(parent);
    lv_obj_remove_style_all(item);
    lv_obj_set_size(item, CONFIG_SUB_OPTION_INACTIVE_W, CONFIG_SUB_OPTION_INACTIVE_H);
    lv_obj_set_pos(item, 0, y);
    lv_obj_set_style_radius(item, 10, LV_PART_MAIN | LV_STATE_DEFAULT);
    create_label(item, text, 0xFFFFFF);
    intptr_t event_data = ((intptr_t)config_item << 8) | index;
    lv_obj_add_event_cb(item, option_item_event, LV_EVENT_ALL, (void *)event_data);
    return item;
}

static lv_obj_t * create_option_list(lv_obj_t * parent, const char * option_a, const char * option_b,
                                     int x, int y, config_save_item_t config_item)
{
    lv_obj_t * list = lv_obj_create(parent);
    lv_obj_remove_style_all(list);
    lv_obj_set_size(list, CONFIG_SUB_OPTION_SLOT_W, CONFIG_SUB_LIST_H);
    lv_obj_set_pos(list, x, y);
    lv_obj_remove_flag(list, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scrollbar_mode(list, LV_SCROLLBAR_MODE_OFF);

    create_option_item(list, option_a, 0, config_item, 0);
    create_option_item(list, option_b, CONFIG_SUB_OPTION_SLOT_H + CONFIG_SUB_OPTION_GAP, config_item, 1);
    apply_option_list_style(list, config_save_get(config_item));
    return list;
}

static lv_obj_t * create_three_option_list(lv_obj_t * parent,
                                           const char * option_a,
                                           const char * option_b,
                                           const char * option_c,
                                           int x, int y,
                                           config_save_item_t config_item)
{
    lv_obj_t * list = lv_obj_create(parent);
    lv_obj_remove_style_all(list);
    lv_obj_set_size(list, CONFIG_SUB_OPTION_SLOT_W, CONFIG_SUB_LIST3_H);
    lv_obj_set_pos(list, x, y);
    lv_obj_remove_flag(list, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scrollbar_mode(list, LV_SCROLLBAR_MODE_OFF);

    create_option_item(list, option_a, 0, config_item, 0);
    create_option_item(list, option_b, CONFIG_SUB_OPTION_SLOT_H + CONFIG_SUB_OPTION_GAP, config_item, 1);
    create_option_item(list, option_c, (CONFIG_SUB_OPTION_SLOT_H + CONFIG_SUB_OPTION_GAP) * 2,
                       config_item, 2);
    apply_option_list_style(list, config_save_get(config_item));
    return list;
}

static void apply_button_focus(lv_obj_t * obj, bool focused)
{
    if(obj == NULL) {
        return;
    }

    lv_obj_set_style_outline_width(obj, focused ? 4 : 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_outline_color(obj, lv_color_hex(0xFFFFFF), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_outline_opa(obj, focused ? 230 : 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_outline_pad(obj, focused ? 6 : 0, LV_PART_MAIN | LV_STATE_DEFAULT);
}

static int child_control_count(void)
{
    if(active_config_screen == CONFIG_ACTIVE_GYRO_RECORD) return 1;
    if(active_config_screen == CONFIG_ACTIVE_SOURCE) return 1;
    if(active_config_screen == CONFIG_ACTIVE_PAGES) return check_count;
    if(active_config_screen == CONFIG_ACTIVE_HEADING) return 1;
    if(alarm_group()>=0) return control_count[alarm_group()];
    if(active_config_screen == CONFIG_ACTIVE_TRACK) return 3;

    if(active_config_screen == CONFIG_ACTIVE_UNIT) {
        return 2;
    }
    if(active_config_screen == CONFIG_ACTIVE_LANGUAGE ||
       active_config_screen == CONFIG_ACTIVE_SPEED_RANGE ||
       active_config_screen == CONFIG_ACTIVE_ROTATION ||
       active_config_screen == CONFIG_ACTIVE_BRIGHTNESS ||
       active_config_screen == CONFIG_ACTIVE_FPS_DISPLAY ||
       active_config_screen == CONFIG_ACTIVE_BATTERY_DISPLAY ||
       active_config_screen == CONFIG_ACTIVE_ATTITUDE_FUSION) {
        return 1;
    }
    if(active_config_screen == CONFIG_ACTIVE_SOUND) {
        return 2;
    }
    return 0;
}

static lv_obj_t * child_focus_obj(int index)
{
    if(active_config_screen == CONFIG_ACTIVE_ROTATION) return rotation_list;
    if(active_config_screen == CONFIG_ACTIVE_BRIGHTNESS) return brightness_slider;
    if(active_config_screen == CONFIG_ACTIVE_GYRO_RECORD) return gyro_record_button;
    if(active_config_screen == CONFIG_ACTIVE_SOURCE) return source_list;
    if(active_config_screen == CONFIG_ACTIVE_PAGES) return checks[index];
    if(active_config_screen == CONFIG_ACTIVE_HEADING) return heading_list;
    if(active_config_screen == CONFIG_ACTIVE_TRACK)
        return index == 0 ? track_mode_list : index == 1 ? track_interval_slider : track_manual_button;
    if(alarm_group()>=0) return controls[alarm_group()][index];

    if(active_config_screen == CONFIG_ACTIVE_UNIT) {
        return index == 0 ? unit_speed_list : unit_altitude_list;
    }
    if(active_config_screen == CONFIG_ACTIVE_LANGUAGE) {
        return language_list;
    }
    if(active_config_screen == CONFIG_ACTIVE_SPEED_RANGE) {
        return speed_range_list;
    }

    if(active_config_screen == CONFIG_ACTIVE_FPS_DISPLAY) {
        return fps_display_list;
    }
    if(active_config_screen == CONFIG_ACTIVE_BATTERY_DISPLAY) {
        return battery_display_list;
    }
    if(active_config_screen == CONFIG_ACTIVE_ATTITUDE_FUSION) {
        return attitude_fusion_list;
    }
    if(active_config_screen == CONFIG_ACTIVE_SOUND) {
        return index == 0 ? sound_volume_panel : sound_beep_enable_list;
    }
    return NULL;
}

static void update_child_button_focus(void)
{
    int count = child_control_count();
    for(int i = 0; i < count; i++) {
        apply_button_focus(child_focus_obj(i), i == selected_child_control);
    }
}

static void set_active_config_screen(config_active_screen_t screen)
{
    active_config_screen = screen;
    selected_child_control = 0;
    update_child_button_focus();
}

static void set_option_value(lv_obj_t * list, config_save_item_t config_item, uint8_t value)
{
    uint8_t previous = config_save_get(config_item);
    if(config_item == CONFIG_SAVE_ROTATION) {
        if(lvgl_set_screen_rotation(value)) apply_option_list_style(list, value);
        return;
    }
    if(config_save_set(config_item, value)) {
        apply_option_list_style(list, value);
        if(config_item == CONFIG_SAVE_BEEP_ENABLE) {
            audio_set_enabled(value != 0);
        }
        if(config_item == CONFIG_SAVE_FPS_DISPLAY) {
            fps_monitor_set_visible(value == FPS_DISPLAY_ON);
        }
        if(config_item == CONFIG_SAVE_LANGUAGE && previous != value) {
            i18n_set_language((i18n_language_t)value);
            if(!language_refresh_pending) {
                language_refresh_pending = true;
                lv_async_call(refresh_language_async, NULL);
            }
        }
    }
}

static void adjust_focused_config_value(int direction)
{
    if(direction == 0) {
        return;
    }
    if(active_config_screen == CONFIG_ACTIVE_THEME) {
        select_theme((theme_index() + direction + MENU_THEME_OPTIONS) % MENU_THEME_OPTIONS);
        return;
    }
    if(active_config_screen == CONFIG_ACTIVE_ROTATION) {
        int next = (config_save_get(CONFIG_SAVE_ROTATION) + direction + 4) % 4;
        set_option_value(rotation_list, CONFIG_SAVE_ROTATION, next);
        return;
    }
    if(active_config_screen == CONFIG_ACTIVE_BRIGHTNESS) {
        apply_brightness(lv_slider_get_value(brightness_slider) + direction * 5, true);
        return;
    }

    if(active_config_screen == CONFIG_ACTIVE_SOURCE) {
        set_option_value(source_list, CONFIG_SAVE_SPEED_SOURCE, !config_save_get(CONFIG_SAVE_SPEED_SOURCE));
        audio_beep_play();
        return;
    }
    if(active_config_screen == CONFIG_ACTIVE_PAGES) {
        lv_obj_t *box=checks[selected_child_control];
        lv_obj_set_state(box,LV_STATE_CHECKED,!lv_obj_has_state(box,LV_STATE_CHECKED));
        lv_obj_send_event(box,LV_EVENT_VALUE_CHANGED,NULL);
        return;
    }
    if(active_config_screen == CONFIG_ACTIVE_HEADING) {
        set_option_value(heading_list, CONFIG_SAVE_HEADING_SOURCE,
                         config_save_get(CONFIG_SAVE_HEADING_SOURCE) == 0 ? 1 : 0);
        audio_beep_play();
        return;
    }
    if(alarm_group()>=0) {
        lv_obj_t *ctl=child_focus_obj(selected_child_control);
        if(lv_obj_check_type(ctl,&lv_switch_class)) {
            lv_obj_set_state(ctl,LV_STATE_CHECKED,!lv_obj_has_state(ctl,LV_STATE_CHECKED));
            lv_obj_send_event(ctl,LV_EVENT_VALUE_CHANGED,NULL);
        } else if(alarm_group()==DRIVE){
            lv_obj_t *range=drive_sliders[selected_child_control/3];
            if(selected_child_control%3==1)
                lv_slider_set_start_value(range,lv_slider_get_left_value(range)+direction,LV_ANIM_OFF);
            else lv_slider_set_value(range,lv_slider_get_value(range)+direction,LV_ANIM_OFF);
            lv_obj_send_event(range,LV_EVENT_RELEASED,NULL);
            audio_beep_play();
        } else {
            lv_slider_set_value(ctl,lv_slider_get_value(ctl)+direction,LV_ANIM_OFF);
            lv_obj_send_event(ctl,LV_EVENT_RELEASED,NULL);
            audio_beep_play();
        }
        return;
    }
    if(active_config_screen == CONFIG_ACTIVE_TRACK) {
        if(active_config_screen == CONFIG_ACTIVE_TRACK && selected_child_control == 0) {
            set_option_value(track_mode_list, CONFIG_SAVE_TRACK_MODE,
                             config_save_get(CONFIG_SAVE_TRACK_MODE) == 0 ? 1 : 0);
            track_recorder_set_manual(false);
            track_screen_update(NULL);
        }
        else if(active_config_screen == CONFIG_ACTIVE_TRACK && selected_child_control == 2) {
            lv_obj_send_event(track_manual_button, LV_EVENT_CLICKED, NULL);
        }
        else {
            lv_obj_t * slider = track_interval_slider;
            lv_slider_set_value(slider, lv_slider_get_value(slider) + direction, LV_ANIM_OFF);
            lv_obj_send_event(slider, LV_EVENT_VALUE_CHANGED, NULL);
            lv_obj_send_event(slider, LV_EVENT_RELEASED, NULL);
        }
        audio_beep_play();
        return;
    }

    if(active_config_screen == CONFIG_ACTIVE_UNIT) {
        config_save_item_t item = selected_child_control == 0 ? CONFIG_SAVE_SPEED_UNIT : CONFIG_SAVE_ALTITUDE_UNIT;
        lv_obj_t * list = selected_child_control == 0 ? unit_speed_list : unit_altitude_list;
        uint8_t value = config_save_get(item);
        set_option_value(list, item, value == 0 ? 1 : 0);
        audio_beep_play();
        return;
    }

    if(active_config_screen == CONFIG_ACTIVE_SPEED_RANGE) {
        int value = (int)config_save_get(CONFIG_SAVE_SPEED_RANGE) + direction;
        if(value < SPEED_RANGE_240) {
            value = SPEED_RANGE_960;
        }
        else if(value > SPEED_RANGE_960) {
            value = SPEED_RANGE_240;
        }
        set_option_value(speed_range_list, CONFIG_SAVE_SPEED_RANGE, (uint8_t)value);
        audio_beep_play();
        return;
    }

    if(active_config_screen == CONFIG_ACTIVE_LANGUAGE) {
        uint8_t value = config_save_get(CONFIG_SAVE_LANGUAGE);
        set_option_value(language_list, CONFIG_SAVE_LANGUAGE, value == 0 ? 1 : 0);
        audio_beep_play();
        return;
    }

    if(active_config_screen == CONFIG_ACTIVE_FPS_DISPLAY) {
        uint8_t value = config_save_get(CONFIG_SAVE_FPS_DISPLAY);
        set_option_value(fps_display_list, CONFIG_SAVE_FPS_DISPLAY, value == 0 ? 1 : 0);
        audio_beep_play();
        return;
    }

    if(active_config_screen == CONFIG_ACTIVE_BATTERY_DISPLAY) {
        uint8_t value = config_save_get(CONFIG_SAVE_BATTERY_DISPLAY);
        set_option_value(battery_display_list, CONFIG_SAVE_BATTERY_DISPLAY, value == 0 ? 1 : 0);
        audio_beep_play();
        return;
    }

    if(active_config_screen == CONFIG_ACTIVE_ATTITUDE_FUSION) {
        uint8_t value = config_save_get(CONFIG_SAVE_ATTITUDE_FUSION);
        set_option_value(attitude_fusion_list, CONFIG_SAVE_ATTITUDE_FUSION, value == 0 ? 1 : 0);
        audio_beep_play();
        return;
    }

    if(active_config_screen == CONFIG_ACTIVE_SOUND) {
        if(selected_child_control == 0 && sound_volume_slider != NULL) {
            int32_t volume = lv_slider_get_value(sound_volume_slider) + direction * 5;
            if(volume < 0) {
                volume = CONFIG_BEEP_VOLUME_MIN;
            }
            if(volume > CONFIG_BEEP_VOLUME_MAX) {
                volume = CONFIG_BEEP_VOLUME_MAX;
            }
            lv_slider_set_value(sound_volume_slider, volume, LV_ANIM_ON);
            update_sound_volume_label((uint8_t)volume);
            if(config_save_set(CONFIG_SAVE_BEEP_VOLUME, (uint8_t)volume)) {
                audio_set_volume((uint8_t)volume);
                audio_beep_play();
            }
            return;
        }

        uint8_t value = config_save_get(CONFIG_SAVE_BEEP_ENABLE);
        set_option_value(sound_beep_enable_list, CONFIG_SAVE_BEEP_ENABLE, value == 0 ? 1 : 0);
        audio_beep_play();
    }
}

static lv_obj_t * create_input_box(lv_obj_t * parent, int x, int y)
{
    lv_obj_t * ta = lv_textarea_create(parent);
    lv_textarea_set_one_line(ta, true);
    lv_textarea_set_max_length(ta, 6);
    lv_textarea_set_text(ta, "");
    lv_textarea_set_placeholder_text(ta, "");
    lv_obj_set_size(ta, CONFIG_SUB_OPTION_SLOT_W, CONFIG_SUB_LABEL_H);
    lv_obj_set_pos(ta, x, y);
    lv_obj_set_style_radius(ta, 10, LV_PART_MAIN | LV_STATE_DEFAULT);
    set_obj_bg(ta, 0x9CA3AF, 92);
    lv_obj_set_style_border_width(ta, 1, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_color(ta, lv_color_hex(0xE5E7EB), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_opa(ta, 130, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_width(ta, 8, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_color(ta, lv_color_hex(0xFFFFFF), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_opa(ta, 32, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_pad_all(ta, 10, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_font(ta, config_font(), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_color(ta, lv_color_hex(0xFFFFFF), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_text_align(ta, LV_TEXT_ALIGN_CENTER, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_color(ta, lv_color_hex(0x22C55E), LV_PART_CURSOR | LV_STATE_FOCUSED);
    lv_obj_set_style_border_width(ta, 3, LV_PART_CURSOR | LV_STATE_FOCUSED);
    lv_obj_set_style_border_side(ta, LV_BORDER_SIDE_LEFT, LV_PART_CURSOR | LV_STATE_FOCUSED);
    return ta;
}

static void pressure_key_event(lv_event_t * e)
{
    if(lv_event_get_code(e) != LV_EVENT_CLICKED || pressure_input == NULL) {
        return;
    }

    audio_beep_play();
    const char * key = (const char *)lv_event_get_user_data(e);
    if(key[0] >= '0' && key[0] <= '9') {
        if(!pressure_input_editing) {
            lv_textarea_set_text(pressure_input, "");
            pressure_input_editing = true;
        }
        lv_textarea_add_char(pressure_input, key[0]);
    }
    else if(key[0] == 'D') {
        pressure_input_editing = true;
        lv_textarea_delete_char(pressure_input);
    }
    else if(key[0] == 'O') {
        const char * text = lv_textarea_get_text(pressure_input);
        uint32_t pressure_hpa = 0;
        while(*text >= '0' && *text <= '9') {
            pressure_hpa = pressure_hpa * 10U + (uint32_t)(*text - '0');
            text++;
        }
        if(*text == '\0' && config_save_set_pressure(pressure_hpa)) {
            pressure_input_editing = false;
            lv_obj_clear_state(pressure_input, LV_STATE_FOCUSED);
        }
    }
}

static void update_sound_volume_label(uint8_t volume)
{
    if(sound_volume_value_label != NULL) {
        lv_label_set_text_fmt(sound_volume_value_label, "%u", (unsigned)volume);
    }
}

static uint8_t sound_volume_slider_value(void)
{
    int32_t value = sound_volume_slider != NULL ? lv_slider_get_value(sound_volume_slider) : 0;
    if(value < 0) {
        value = CONFIG_BEEP_VOLUME_MIN;
    }
    if(value > CONFIG_BEEP_VOLUME_MAX) {
        value = CONFIG_BEEP_VOLUME_MAX;
    }
    return (uint8_t)value;
}

static void sound_volume_slider_event(lv_event_t * e)
{
    lv_event_code_t code = lv_event_get_code(e);
    if(code == LV_EVENT_GESTURE) {
        lv_event_stop_bubbling(e);
        return;
    }
    if(code != LV_EVENT_VALUE_CHANGED &&
       code != LV_EVENT_RELEASED &&
       code != LV_EVENT_PRESS_LOST) {
        return;
    }
    if(sound_volume_slider == NULL) {
        return;
    }

    uint8_t volume = sound_volume_slider_value();
    update_sound_volume_label(volume);

    if(code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
        if(config_save_set(CONFIG_SAVE_BEEP_VOLUME, volume)) {
            audio_set_volume(volume);
            audio_beep_play();
        }
    }
}

static lv_obj_t * create_key_button_ex(lv_obj_t * parent, const char * text, int x, int y, int w, int h,
                                       const char * key, lv_event_cb_t event_cb)
{
    lv_obj_t * btn = lv_button_create(parent);
    lv_obj_remove_style_all(btn);
    lv_obj_set_size(btn, w, h);
    lv_obj_set_pos(btn, x, y);
    lv_obj_set_style_radius(btn, 10, LV_PART_MAIN | LV_STATE_DEFAULT);
    set_obj_bg(btn, 0x111827, 220);
    lv_obj_set_style_border_width(btn, 2, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_color(btn, lv_color_hex(0xE9FFFF), LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_opa(btn, 220, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_color(btn, lv_color_hex(0x22C55E), LV_PART_MAIN | LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(btn, 255, LV_PART_MAIN | LV_STATE_PRESSED);
    lv_obj_set_style_border_color(btn, lv_color_hex(0x86EFAC), LV_PART_MAIN | LV_STATE_PRESSED);
    lv_obj_set_style_border_opa(btn, 255, LV_PART_MAIN | LV_STATE_PRESSED);
    lv_obj_set_style_shadow_width(btn, 14, LV_PART_MAIN | LV_STATE_PRESSED);
    lv_obj_set_style_shadow_color(btn, lv_color_hex(0x22C55E), LV_PART_MAIN | LV_STATE_PRESSED);
    lv_obj_set_style_shadow_opa(btn, 180, LV_PART_MAIN | LV_STATE_PRESSED);
    create_label(btn, text, 0xFFFFFF);
    lv_obj_add_event_cb(btn, event_cb, LV_EVENT_ALL, (void *)key);
    return btn;
}

static lv_obj_t * create_key_button(lv_obj_t * parent, const char * text, int x, int y, int w, int h, const char * key)
{
    return create_key_button_ex(parent, text, x, y, w, h, key, pressure_key_event);
}

static void create_pressure_keypad(lv_obj_t * parent)
{
    lv_obj_t * panel = lv_obj_create(parent);
    lv_obj_remove_style_all(panel);
    lv_obj_set_size(panel, CONFIG_PRESSURE_KEYPAD_W, CONFIG_PRESSURE_KEYPAD_H);
    lv_obj_set_pos(panel, CONFIG_PRESSURE_KEYPAD_X, CONFIG_PRESSURE_KEYPAD_Y);

    static const char * digit_keys[] = {"1", "2", "3", "4", "5", "6", "7", "8", "9", "0"};
    for(int i = 0; i < 10; i++) {
        int col = i % 3;
        int row = i / 3;
        create_key_button(panel, digit_keys[i],
                          col * (CONFIG_PRESSURE_KEY_W + CONFIG_PRESSURE_KEY_GAP_X),
                          row * (CONFIG_PRESSURE_KEY_H + CONFIG_PRESSURE_KEY_GAP_Y),
                          CONFIG_PRESSURE_KEY_W, CONFIG_PRESSURE_KEY_H, digit_keys[i]);
    }
    create_key_button(panel, "DEL",
                      CONFIG_PRESSURE_KEY_W + CONFIG_PRESSURE_KEY_GAP_X,
                      3 * (CONFIG_PRESSURE_KEY_H + CONFIG_PRESSURE_KEY_GAP_Y),
                      CONFIG_PRESSURE_KEY_W, CONFIG_PRESSURE_KEY_H, "D");
    create_key_button(panel, "OK",
                      2 * (CONFIG_PRESSURE_KEY_W + CONFIG_PRESSURE_KEY_GAP_X),
                      3 * (CONFIG_PRESSURE_KEY_H + CONFIG_PRESSURE_KEY_GAP_Y),
                      CONFIG_PRESSURE_KEY_W, CONFIG_PRESSURE_KEY_H, "O");
}

static lv_obj_t * create_sound_volume_slider(lv_obj_t * parent, int x, int y, int h)
{
    lv_obj_t * panel = lv_obj_create(parent);
    lv_obj_remove_style_all(panel);
    lv_obj_set_size(panel, 150, h);
    lv_obj_set_pos(panel, x, y);
    lv_obj_remove_flag(panel, LV_OBJ_FLAG_SCROLLABLE);

    sound_volume_slider = lv_slider_create(panel);
    lv_obj_set_size(sound_volume_slider, 38, h);
    lv_obj_align(sound_volume_slider, LV_ALIGN_CENTER, 0, 0);
    lv_slider_set_orientation(sound_volume_slider, LV_SLIDER_ORIENTATION_VERTICAL);
    lv_slider_set_range(sound_volume_slider, CONFIG_BEEP_VOLUME_MIN, CONFIG_BEEP_VOLUME_MAX);
    lv_slider_set_value(sound_volume_slider, config_save_get(CONFIG_SAVE_BEEP_VOLUME), LV_ANIM_OFF);
    lv_obj_set_style_radius(sound_volume_slider, 8, LV_PART_MAIN);
    lv_obj_set_style_radius(sound_volume_slider, 8, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(sound_volume_slider, lv_color_hex(0x111827), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(sound_volume_slider, 220, LV_PART_MAIN);
    lv_obj_set_style_bg_color(sound_volume_slider, lv_color_hex(0x22C55E), LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(sound_volume_slider, 255, LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(sound_volume_slider, LV_OPA_TRANSP, LV_PART_KNOB);
    lv_obj_set_style_pad_all(sound_volume_slider, 0, LV_PART_KNOB);
    lv_obj_set_style_transform_width(sound_volume_slider, 0, LV_PART_KNOB);
    lv_obj_set_style_transform_height(sound_volume_slider, 0, LV_PART_KNOB);
    lv_obj_add_event_cb(sound_volume_slider, sound_volume_slider_event, LV_EVENT_ALL, NULL);

    sound_volume_value_label = lv_label_create(panel);
    lv_obj_set_size(sound_volume_value_label, 64, 42);
    lv_obj_align_to(sound_volume_value_label, sound_volume_slider, LV_ALIGN_OUT_LEFT_MID, -12, 0);
    lv_obj_set_style_text_font(sound_volume_value_label, config_font(), 0);
    lv_obj_set_style_text_color(sound_volume_value_label, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_text_align(sound_volume_value_label, LV_TEXT_ALIGN_RIGHT, 0);
    update_sound_volume_label(config_save_get(CONFIG_SAVE_BEEP_VOLUME));

    return panel;
}

static lv_obj_t * create_calibration_text(lv_obj_t * parent, const char * text,
                                          int x, int y, int w, int h, uint32_t color)
{
    lv_obj_t * label = lv_label_create(parent);
    lv_obj_set_pos(label, x, y);
    lv_obj_set_size(label, w, h);
    lv_label_set_text(label, text);
    lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_style_text_font(label, config_font(), 0);
    lv_obj_set_style_text_color(label, lv_color_hex(color), 0);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    return label;
}

static lv_obj_t * create_config_content(lv_obj_t * screen, uint32_t bg_color, uint8_t bg_opa)
{
    lv_obj_t * content = lv_obj_create(screen);
    lv_obj_remove_style_all(content);
    lv_obj_remove_flag(content, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_pos(content, CONFIG_SCREEN_X, CONFIG_SCREEN_Y);
    lv_obj_set_size(content, CONFIG_SCREEN_W, CONFIG_SCREEN_H);
    set_obj_bg(content, bg_color, bg_opa);
    return content;
}

static lv_obj_t * create_page_shell(lv_obj_t ** screen)
{
    *screen = lv_obj_create(NULL);
    prepare_config_root(*screen);
    lv_obj_add_event_cb(*screen, left_right_return_event, LV_EVENT_ALL, NULL);
    lv_obj_t * content = create_config_content(*screen, CONFIG_SUB_BG_COLOR, CONFIG_SUB_BG_OPA);
    add_top_return_hotspot(content);
    add_physical_left_return_hotspot(*screen, left_right_return_event);
    return content;
}

// Estimate task load from the fraction of ticks spent outside each idle task.
// Only sample while this page is open. Each counter has a single ISR writer.
typedef struct {
    TaskHandle_t idle;
    volatile uint32_t ticks, busy;
    uint32_t last_ticks, last_busy;
    bool registered;
} cpu_sample_t;
static DRAM_ATTR cpu_sample_t cpu_samples[configNUMBER_OF_CORES];
static lv_timer_t *status_timer;
static lv_obj_t *status_values[8], *status_names[8], *status_title;

static void IRAM_ATTR status_tick(void)
{
    cpu_sample_t *s=&cpu_samples[xPortGetCoreID()];
    if(xTaskGetCurrentTaskHandle()!=s->idle) s->busy++;
    s->ticks++;
}

static void status_update(lv_timer_t *timer)
{
    for(int i=0;i<configNUMBER_OF_CORES;i++){
        cpu_sample_t *s=&cpu_samples[i];
        uint32_t ticks=s->ticks, busy=s->busy;
        uint32_t elapsed=ticks-s->last_ticks, active=busy-s->last_busy;
        s->last_ticks=ticks;
        s->last_busy=busy;
        if(timer && elapsed && s->registered)
            lv_label_set_text_fmt(status_values[i],"%u%%",(unsigned)((LV_MIN(active,elapsed)*100+elapsed/2)/elapsed));
        else lv_label_set_text(status_values[i],"--");
    }
    for(int i=0;i<2;i++){
        uint32_t caps=MALLOC_CAP_8BIT | (i?MALLOC_CAP_SPIRAM:MALLOC_CAP_INTERNAL);
        size_t total=heap_caps_get_total_size(caps), used=total-heap_caps_get_free_size(caps);
        if(total) lv_label_set_text_fmt(status_values[i+2],"%u / %u KiB   %u%%",
            (unsigned)(used/1024),(unsigned)(total/1024),(unsigned)((used*100+total/2)/total));
        else lv_label_set_text(status_values[i+2],"--");
    }
    battery_status_t bat=battery_get_status();
    if(bat.state==BATTERY_STATE_PRESENT_ESTIMATED)
        lv_label_set_text_fmt(status_values[4],"%d.%03d V   %d%%",bat.voltage_mv/1000,bat.voltage_mv%1000,bat.percent);
    else lv_label_set_text(status_values[4],bat.state==BATTERY_STATE_ABSENT?i18n_get(I18N_STATUS_ABSENT):"--");
    lv_label_set_text(status_values[5],bat.external_power_known?
        i18n_get(bat.external_power_present?I18N_STATUS_ON:I18N_STATUS_OFF):"--");
    float volts=get_obd_adapter_voltage();
    if(isfinite(volts)){
        int tenths=(int)(volts*10+0.5f);
        lv_label_set_text_fmt(status_values[6],"%d.%d V",tenths/10,tenths%10);
    }else lv_label_set_text(status_values[6],"--");
    unsigned sec=esp_timer_get_time()/1000000;
    lv_label_set_text_fmt(status_values[7],"%02u:%02u:%02u",sec/3600,sec/60%60,sec%60);
}

static void status_event(lv_event_t *event)
{
    if(lv_event_get_target(event)!=status_screen) return;
    lv_event_code_t code=lv_event_get_code(event);
    if(code==LV_EVENT_SCREEN_LOAD_START){
        const i18n_text_id_t names[]={I18N_STATUS_RAM,I18N_STATUS_BAT,I18N_STATUS_USB,I18N_STATUS_TIME};
        const int rows[]={2,4,5,7};
        lv_label_set_text(status_names[6],i18n_get_language()==I18N_LANGUAGE_ZH_CN?"OBD 电压":"OBD voltage");
        lv_label_set_text(status_title,i18n_get(I18N_MENU_STATUS));
        for(int i=0;i<4;i++) lv_label_set_text(status_names[rows[i]],i18n_get(names[i]));
        for(int i=0;i<configNUMBER_OF_CORES;i++){
            lv_label_set_text_fmt(status_names[i],"%s %d",i18n_get(I18N_STATUS_CPU),i);
            cpu_sample_t *s=&cpu_samples[i];
            s->idle=xTaskGetIdleTaskHandleForCore(i);
            s->last_ticks=s->ticks;
            s->last_busy=s->busy;
            if(!s->registered) s->registered=esp_register_freertos_tick_hook_for_cpu(status_tick,i)==ESP_OK;
        }
        status_update(NULL);
        if(!status_timer) status_timer=lv_timer_create(status_update,1000,NULL);
    }else if(code==LV_EVENT_SCREEN_UNLOADED || code==LV_EVENT_DELETE){
        if(status_timer){lv_timer_delete(status_timer);status_timer=NULL;}
        for(int i=0;i<configNUMBER_OF_CORES;i++){
            if(cpu_samples[i].registered) esp_deregister_freertos_tick_hook_for_cpu(status_tick,i);
            cpu_samples[i].registered=false;
        }
    }
}

static void status_screen_init(void)
{
    lv_obj_t *page=create_page_shell(&status_screen);
    status_title=create_calibration_text(page,"",80,39,CONFIG_SCREEN_W-160,44,0xffffff);
    for(int i=0;i<8;i++){
        int y=93+i*46;
        status_names[i]=create_calibration_text(page,i==3?"PSRAM":"",26,y,156,39,0xb6c6d8);
        status_values[i]=create_calibration_text(page,"--",184,y,CONFIG_SCREEN_W-210,39,0x00ffff);
        lv_obj_set_style_text_font(status_names[i],&app_font_22,0);
        lv_obj_set_style_text_font(status_values[i],&app_font_22,0);
        lv_obj_set_style_text_align(status_names[i],LV_TEXT_ALIGN_LEFT,0);
        lv_obj_set_style_text_align(status_values[i],LV_TEXT_ALIGN_RIGHT,0);
    }
    lv_obj_add_event_cb(status_screen,status_event,LV_EVENT_ALL,NULL);
    enable_screen_right_return(page);
}

static void attitude_zero_update(lv_timer_t * timer)
{
    (void)timer;
    attitude_angles_t angles;
    bool valid = attitude_get_angles(&angles);
    const i18n_text_id_t ids[] = {I18N_ZERO_ROLL, I18N_ZERO_PITCH, I18N_ZERO_YAW};
    float values[3] = {0, 0, 0};
    if(valid) { values[0]=angles.roll; values[1]=angles.pitch; values[2]=angles.yaw; }
    for(int i=0; i<3; i++) {
        if(valid) {
            /* Avoid displaying negative zero from floating point roundoff. */
            float value = fabsf(values[i]) < 0.05f ? 0.0f : values[i];
            lv_label_set_text_fmt(attitude_angle_labels[i], i18n_get(I18N_ZERO_ANGLE_FMT), i18n_get(ids[i]), (double)value);
        } else {
            lv_label_set_text_fmt(attitude_angle_labels[i], "%s: --", i18n_get(ids[i]));
        }
    }
}

void configlvgl_button_confirm_long(void)
{
    if(active_config_screen != CONFIG_ACTIVE_ATTITUDE_ZERO
       || lv_screen_active() != attitude_zero_screen) return;
    bool saved = attitude_zero_current();
    lv_label_set_text(attitude_zero_status, i18n_get(saved ? I18N_ZERO_SAVED : I18N_ZERO_FAILED));
    if(saved) audio_beep_play();
    attitude_zero_update(NULL);
}

static void attitude_zero_touch_event(lv_event_t * e)
{
    if(lv_event_get_code(e) == LV_EVENT_LONG_PRESSED) configlvgl_button_confirm_long();
}

static void attitude_zero_screen_event(lv_event_t * e)
{
    if(lv_event_get_target(e) != attitude_zero_screen) return;
    lv_event_code_t code=lv_event_get_code(e);
    if(code == LV_EVENT_SCREEN_LOADED) {
        lv_label_set_text(attitude_zero_status, i18n_get(I18N_ZERO_HINT));
        attitude_zero_update(NULL);
        if(!attitude_zero_timer) attitude_zero_timer=lv_timer_create(attitude_zero_update,100,NULL);
    } else if(code == LV_EVENT_SCREEN_UNLOADED || code == LV_EVENT_DELETE) {
        if(attitude_zero_timer) { lv_timer_delete(attitude_zero_timer); attitude_zero_timer=NULL; }
    }
}

static void attitude_zero_screen_init(void)
{
    lv_obj_t * page=create_page_shell(&attitude_zero_screen);
    create_calibration_text(page,i18n_get(I18N_MENU_ATTITUDE_ZERO),60,80,CONFIG_SCREEN_W-120,40,0xFFFFFF);
    for(int i=0;i<3;i++) {
        attitude_angle_labels[i]=create_calibration_text(page,"--",60,135+i*48,CONFIG_SCREEN_W-120,42,0x38BDF8);
    }
    attitude_zero_status=create_calibration_text(page,i18n_get(I18N_ZERO_HINT),60,286,CONFIG_SCREEN_W-120,82,0xFFFFFF);
    lv_obj_t * button=lv_button_create(page);
    lv_obj_set_size(button,CONFIG_SCREEN_W-160,60);
    lv_obj_set_pos(button,80,380);
    create_label(button,i18n_get(I18N_ZERO_HOLD),0xFFFFFF);
    lv_obj_add_event_cb(button,attitude_zero_touch_event,LV_EVENT_LONG_PRESSED,NULL);
    enable_screen_right_return(attitude_zero_screen);
    lv_obj_add_event_cb(attitude_zero_screen,attitude_zero_screen_event,LV_EVENT_ALL,NULL);
}

static void unit_screen_init(void)
{
    lv_obj_t * page = create_page_shell(&unit_screen);
    create_option_label(page, i18n_get(I18N_SPEED_UNIT), 40, 92);
    unit_speed_list = create_option_list(page, i18n_get(I18N_KNOT), i18n_get(I18N_KM_PER_HOUR), 280, 95, CONFIG_SAVE_SPEED_UNIT);
    create_option_label(page, i18n_get(I18N_ALTITUDE_UNIT), 40, 292);
    unit_altitude_list = create_option_list(page, i18n_get(I18N_METER), i18n_get(I18N_FEET), 280, 295, CONFIG_SAVE_ALTITUDE_UNIT);
    add_left_return_hotspot(page);
    enable_screen_right_return(page);
}

static void speed_range_screen_init(void)
{
    lv_obj_t * page = create_page_shell(&speed_range_screen);
    create_option_label(page, i18n_get(I18N_MENU_SPEED_RANGE), 40, 202);
    speed_range_list = create_three_option_list(page, "240", "480", "960", 280, 117,
                                                CONFIG_SAVE_SPEED_RANGE);
    add_left_return_hotspot(page);
    enable_screen_right_return(page);
}

static void language_screen_init(void)
{
    lv_obj_t * page = create_page_shell(&language_screen);
    create_option_label(page, i18n_get(I18N_MENU_LANGUAGE_SETTINGS), 40, 206);
    language_list = create_option_list(page, i18n_get(I18N_CHINESE), i18n_get(I18N_ENGLISH), 280, 209, CONFIG_SAVE_LANGUAGE);
    add_left_return_hotspot(page);
    enable_screen_right_return(page);
}

/*
 * 姿态融合：开启 = 陀螺仪 + 加速度计融合，配合运动保护和静止校准；
 * 关闭 = 原来只用加速度计的算法。选中后立即保存，姿态采样任务下一个周期就切换。
 */
static void attitude_fusion_screen_init(void)
{
    lv_obj_t * page = create_page_shell(&attitude_fusion_screen);
    create_option_label(page, i18n_get(I18N_MENU_ATTITUDE_FUSION), 40, 206);
    attitude_fusion_list = create_option_list(page, i18n_get(I18N_ATTITUDE_FUSION_ON),
                                              i18n_get(I18N_ATTITUDE_FUSION_OFF), 280, 209,
                                              CONFIG_SAVE_ATTITUDE_FUSION);
    lv_obj_t * hint = create_calibration_text(page, i18n_get(I18N_FUSION_VEHICLE_HINT),
        85, 320, CONFIG_SCREEN_W - 110, 110, 0xCBD5E1);
    lv_obj_set_style_text_font(hint, &app_font_22, 0);
    add_left_return_hotspot(page);
    enable_screen_right_return(page);
}

static void apply_brightness(int value, bool commit)
{
    value = LV_CLAMP(BRIGHTNESS_MIN, value, BRIGHTNESS_MAX);
    int saved = config_save_get(CONFIG_SAVE_BRIGHTNESS);
    if(bsp_display_brightness_set(value) != ESP_OK ||
       (commit && value != saved && !config_save_set(CONFIG_SAVE_BRIGHTNESS, value))) {
        value = saved;
        bsp_display_brightness_set(saved);
    }
    if(lv_slider_get_value(brightness_slider) != value)
        lv_slider_set_value(brightness_slider, value, LV_ANIM_OFF);
    lv_label_set_text_fmt(brightness_label, "%d%%", value);
}

static void brightness_event(lv_event_t * e)
{
    lv_event_code_t code = lv_event_get_code(e);
    if(code == LV_EVENT_GESTURE) lv_event_stop_bubbling(e);
    if(code == LV_EVENT_VALUE_CHANGED || code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST)
        apply_brightness(lv_slider_get_value(brightness_slider), code != LV_EVENT_VALUE_CHANGED);
}

static void refresh_theme_cards(void)
{
    int current = theme_index();
    lv_obj_set_style_bg_color(lv_obj_get_parent(theme_cards[0]), lv_color_hex(menu_background()), 0);
    for(int i = 0; i < MENU_THEME_OPTIONS; ++i) {
        lv_obj_set_style_border_width(theme_cards[i], 1, 0);
        lv_obj_set_style_border_opa(theme_cards[i], (current == i || palettes[i].name == I18N_THEME_CLEAR) ? LV_OPA_COVER : LV_OPA_50, 0);
        lv_obj_set_style_text_opa(theme_checks[i], current == i ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
    }
}

static void select_theme(int index)
{
    if(index == theme_index()) return;
    if(config_save_set(CONFIG_SAVE_MENU_THEME, palettes[index].saved_id)) {
        lv_obj_set_style_bg_color(lv_obj_get_parent(menu_list), lv_color_hex(menu_background()), 0);
        set_menu_selection(selected_menu, true);
        refresh_theme_cards();
        audio_beep_play();
    }
}

static void theme_event(lv_event_t *event)
{
    select_theme((int)(intptr_t)lv_event_get_user_data(event));
}

static void theme_screen_init(void)
{
    lv_obj_t *page = create_page_shell(&theme_screen);
    create_calibration_text(page, i18n_get(I18N_MENU_THEME), 60, 42, 360, 44, 0xFFFFFF);
    for(int i = 0; i < MENU_THEME_OPTIONS; ++i) {
        const menu_palette_t *p = &palettes[i];
        lv_obj_t *card = theme_cards[i] = lv_button_create(page);
        lv_obj_remove_style_all(card);
        lv_obj_set_size(card, CONFIG_MENU_ACTIVE_W, 62);
        lv_obj_align(card, LV_ALIGN_TOP_MID, 0, 107 + i * 79);
        lv_obj_set_style_radius(card, 26, 0);
        lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(card, lv_color_hex(p->selected), 0);
        lv_obj_set_style_border_color(card, lv_color_hex(p->accent), 0);
        lv_obj_add_event_cb(card, theme_event, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        lv_obj_t *name = create_label(card, i18n_get(p->name), p->name == I18N_THEME_WHITE ? 0x101C2B : 0xFFFFFF);
        lv_obj_set_width(name, 168);
        lv_obj_t *check = theme_checks[i] = lv_label_create(card);
        lv_label_set_text(check, LV_SYMBOL_OK);
        lv_obj_set_style_text_font(check, &lv_font_montserrat_28, 0);
        lv_obj_set_style_text_color(check, lv_color_hex(p->name == I18N_THEME_CLEAR ? 0xFFFFFF : p->accent), 0);
        lv_obj_align(check, LV_ALIGN_LEFT_MID, 26, 0);
    }
    refresh_theme_cards();
    add_left_return_hotspot(page);
    enable_screen_right_return(page);
}

static void rotation_screen_init(void)
{
    lv_obj_t * page = create_page_shell(&rotation_screen);
    create_option_label(page, i18n_get(I18N_MENU_ROTATION), 40, 206);
    rotation_list = lv_obj_create(page);
    lv_obj_remove_style_all(rotation_list);
    int step = CONFIG_SUB_OPTION_SLOT_H + CONFIG_SUB_OPTION_GAP;
    int height = 4 * step - CONFIG_SUB_OPTION_GAP;
    lv_obj_set_size(rotation_list, CONFIG_SUB_OPTION_SLOT_W, height);
    lv_obj_set_pos(rotation_list, 268, (CONFIG_SCREEN_H - height) / 2);
    lv_obj_remove_flag(rotation_list, LV_OBJ_FLAG_SCROLLABLE);
    const char * const choices[] = {"0°","90°","180°","270°"};
    for(int i=0;i<4;i++) create_option_item(rotation_list, choices[i], i*step, CONFIG_SAVE_ROTATION, i);
    apply_option_list_style(rotation_list, config_save_get(CONFIG_SAVE_ROTATION));
    add_left_return_hotspot(page);
    enable_screen_right_return(page);
}

static void brightness_screen_init(void)
{
    lv_obj_t * page = create_page_shell(&brightness_screen);
    create_calibration_text(page, i18n_get(I18N_MENU_BRIGHTNESS), 52, 184, 212, 48, 0xFFFFFF);
    brightness_label = create_calibration_text(page, "", 52, 240, 212, 48, 0xFFD166);
    int value = config_save_get(CONFIG_SAVE_BRIGHTNESS);
    lv_label_set_text_fmt(brightness_label, "%d%%", value);
    brightness_slider = lv_slider_create(page);
    lv_obj_set_size(brightness_slider, 46, 282);
    lv_obj_set_pos(brightness_slider, 306, 99);
    lv_slider_set_orientation(brightness_slider, LV_SLIDER_ORIENTATION_VERTICAL);
    lv_slider_set_range(brightness_slider, BRIGHTNESS_MIN, BRIGHTNESS_MAX);
    lv_slider_set_value(brightness_slider, value, LV_ANIM_OFF);
    lv_obj_set_style_bg_color(brightness_slider, lv_color_hex(0x334155), LV_PART_MAIN);
    lv_obj_set_style_bg_color(brightness_slider, lv_color_hex(0xFBBF24), LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(brightness_slider, lv_color_white(), LV_PART_KNOB);
    lv_obj_set_ext_click_area(brightness_slider, 18);
    lv_obj_add_event_cb(brightness_slider, brightness_event, LV_EVENT_ALL, NULL);
    add_left_return_hotspot(page);
    enable_screen_right_return(page);
}

/* 电量显示只控制绘制，ADC 采样仍由所选屏幕决定。 */
static void battery_display_screen_init(void)
{
    lv_obj_t * page = create_page_shell(&battery_display_screen);
    create_option_label(page, i18n_get(I18N_MENU_BATTERY_DISPLAY), 40, 206);
    battery_display_list = create_option_list(page, i18n_get(I18N_BATTERY_DISPLAY_ON),
                                             i18n_get(I18N_BATTERY_DISPLAY_OFF), 280, 209,
                                             CONFIG_SAVE_BATTERY_DISPLAY);
    add_left_return_hotspot(page);
    enable_screen_right_return(page);
}

/* 帧率显示：两个选项"开启 / 不开启"，选中后立即对所有界面生效并保存。 */
static void fps_display_screen_init(void)
{
    lv_obj_t * page = create_page_shell(&fps_display_screen);
    create_option_label(page, i18n_get(I18N_MENU_FPS_DISPLAY), 40, 206);
    fps_display_list = create_option_list(page, i18n_get(I18N_FPS_DISPLAY_ON),
                                          i18n_get(I18N_FPS_DISPLAY_OFF), 280, 209,
                                          CONFIG_SAVE_FPS_DISPLAY);
    add_left_return_hotspot(page);
    enable_screen_right_return(page);
}

/*
 * 诊断页（陀螺仪连接 / GPS连接）：数据都是 ASCII，用 Montserrat 字体显示，
 * 标题用菜单字体。页面打开时启动定时器动态刷新，离开时停止。
 */
#define LINK_DIAG_TEXT_X 20
#define LINK_DIAG_TEXT_W (CONFIG_SCREEN_W - LINK_DIAG_TEXT_X * 2)
#define LINK_DIAG_COLOR_OK 0x22C55E
#define LINK_DIAG_COLOR_WARN 0xFACC15
#define LINK_DIAG_COLOR_ERROR 0xF87171
#define LINK_DIAG_COLOR_TEXT 0xE5E7EB

static lv_obj_t * create_diag_label(lv_obj_t * parent, int y, int h,
                                    const lv_font_t * font, uint32_t color)
{
    lv_obj_t * label = lv_label_create(parent);
    lv_obj_set_pos(label, LINK_DIAG_TEXT_X, y);
    lv_obj_set_size(label, LINK_DIAG_TEXT_W, h);
    lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_WRAP);
    lv_label_set_text(label, "");
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_color(label, lv_color_hex(color), 0);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_LEFT, 0);
    return label;
}

static void set_diag_status(lv_obj_t * label, const char * text, uint32_t color)
{
    lv_label_set_text(label, text);
    lv_obj_set_style_text_color(label, lv_color_hex(color), 0);
}

static bool diag_screen_event_is_self(lv_event_t * e)
{
    return lv_event_get_target(e) == lv_event_get_current_target(e);
}

/* ---------- 陀螺仪连接 ---------- */

static void gyro_link_update(lv_timer_t *timer)
{
    qmi_diag_t d;
    qmi_diag_get(&d);
    lv_label_set_text(gyro_link_status_label, d.connected ? "QMI8658  OK" : "QMI8658  OFFLINE");
    char buf[240];
    snprintf(buf,sizeof(buf),"Accel (g)\n%+.2f  %+.2f  %+.2f\nGyro (deg/s)\n%+.1f  %+.1f  %+.1f\nBias %s   Fusion %s\nSamples %lu",
        d.a[0],d.a[1],d.a[2],d.g[0],d.g[1],d.g[2],d.bias_ready?"OK":"WAIT",d.fusion_enabled?"ON":"OFF",(unsigned long)d.sample_count);
    lv_label_set_text(gyro_link_data_label,buf);
    lv_label_set_text(gyro_link_log_label,d.bias_ready ? "Hold here to reset mounting" : "Keep upright and still");
}
static void gyro_link_screen_event(lv_event_t * e)
{
    if(!diag_screen_event_is_self(e)) {
        return;
    }
    lv_event_code_t code = lv_event_get_code(e);
    if(code == LV_EVENT_SCREEN_LOADED) {
        
        gyro_link_update(NULL);
        if(gyro_link_timer == NULL) {
            gyro_link_timer = lv_timer_create(gyro_link_update, 200, NULL);
        }
    }
    else if(code == LV_EVENT_SCREEN_UNLOADED || code == LV_EVENT_DELETE) {
        if(gyro_link_timer != NULL) {
            lv_timer_delete(gyro_link_timer);
            gyro_link_timer = NULL;
        }
        
    }
}

static void reset_mount(lv_event_t *event)
{
    if(qmi_remount()) audio_beep_play();
}
static void gyro_link_screen_init(void)
{
    lv_obj_t * page = create_page_shell(&gyro_link_screen);
    create_calibration_text(page, i18n_get(I18N_MENU_GYRO_LINK),
                            60, 24, CONFIG_SCREEN_W - 120, 40, 0xFFFFFF);
    gyro_link_status_label = create_diag_label(page, 70, 56, &lv_font_montserrat_22, LINK_DIAG_COLOR_WARN);
    gyro_link_data_label = create_diag_label(page, 128, CONFIG_SCREEN_H - 192,
                                             &lv_font_montserrat_22, LINK_DIAG_COLOR_TEXT);
    gyro_link_log_label = create_diag_label(page, CONFIG_SCREEN_H - 58, 52,
                                           &lv_font_montserrat_14, LINK_DIAG_COLOR_TEXT);
    add_left_return_hotspot(page);
    enable_screen_right_return(page);
    lv_obj_add_flag(gyro_link_log_label,LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(gyro_link_log_label,reset_mount,LV_EVENT_LONG_PRESSED,NULL);
    lv_obj_add_event_cb(gyro_link_screen, gyro_link_screen_event, LV_EVENT_ALL, NULL);
}

/* ---------- Manual IMU recording (continues after leaving this page) ---------- */

static void gyro_record_update(lv_timer_t * timer)
{
    (void)timer;
    const FlightRecorderStatus s = flight_recorder_status();
    qmi_diag_t d;
    qmi_diag_get(&d);
    const bool fresh = d.initialized && d.connected && s.sample_age_ms <= 1000;
    const i18n_text_id_t state = s.task_error ? I18N_TRACK_TASK_ERROR :
        s.stopping ? I18N_IMU_SAVING :
        s.requested ? (!fresh ? I18N_IMU_WAIT_SENSOR : s.running ? I18N_TRACK_RECORDING : I18N_IMU_WAIT_SD) :
        s.write_errors ? I18N_IMU_STOP_ERROR : I18N_TRACK_STOPPED;
    lv_label_set_text_fmt(gyro_record_status_label, i18n_get(I18N_IMU_STATUS_FMT),
        i18n_get(state), (unsigned long)s.elapsed_s, (unsigned long)s.written,
        (unsigned long)s.dropped, (unsigned long)s.write_errors);
    /* Show the sampler's mode, not just the saved menu selection.  A log
     * labelled as an ON test can otherwise contain only fusion=0 samples. */
    attitude_angles_t angles;
    const bool attitude_valid = attitude_get_angles(&angles);
    const bool mode_valid = d.initialized && d.connected && d.sample_count != 0 && attitude_valid;
    const bool wanted = config_save_get(CONFIG_SAVE_ATTITUDE_FUSION) == ATTITUDE_FUSION_ON;
    const char * mode = !mode_valid ? "WAIT" : d.fusion_enabled ? "ON" : "OFF";
    char angle_text[56];
    if(attitude_valid) snprintf(angle_text, sizeof(angle_text), "P %+.1f deg | R %+.1f deg",
        (double)angles.pitch, (double)angles.roll);
    else snprintf(angle_text, sizeof(angle_text), "P -- | R -- (no fresh attitude)");
    lv_label_set_text_fmt(gyro_record_details_label,
        "FUSION actual %s | set %s\n%s\nBIAS %s | REST %s\n%s",
        mode, wanted ? "ON" : "OFF", angle_text,
        d.bias_ready ? "READY" : "WAIT", d.rest_confirmed ? "YES" : "NO",
        s.filename[0] ? s.filename : "/sdcard/flight-log/imu-xxxx.csv");
    lv_obj_set_style_text_color(gyro_record_details_label,
        lv_color_hex(!mode_valid || d.fusion_enabled != wanted ? LINK_DIAG_COLOR_WARN : LINK_DIAG_COLOR_TEXT), 0);
    lv_label_set_text(gyro_record_button_label, i18n_get(s.requested ? I18N_TRACK_STOP : I18N_TRACK_START));
    if(s.stopping || s.task_error) lv_obj_add_state(gyro_record_button, LV_STATE_DISABLED);
    else lv_obj_remove_state(gyro_record_button, LV_STATE_DISABLED);
}

static void gyro_record_toggle(void)
{
    const FlightRecorderStatus s = flight_recorder_status();
    if(s.stopping || s.task_error) return;
    if(s.requested) flight_recorder_stop();
    else if(!flight_recorder_start()) return;
    gyro_record_update(NULL);
    audio_beep_play();
}

static void gyro_record_click(lv_event_t * e)
{
    if(lv_event_get_code(e) == LV_EVENT_CLICKED) gyro_record_toggle();
}

static void gyro_record_event(lv_event_t * e)
{
    if(!diag_screen_event_is_self(e)) return;
    const lv_event_code_t code = lv_event_get_code(e);
    if(code == LV_EVENT_SCREEN_LOADED) {
        
        gyro_record_update(NULL);
        if(!gyro_record_timer) gyro_record_timer = lv_timer_create(gyro_record_update, 250, NULL);
    }
    else if(code == LV_EVENT_SCREEN_UNLOADED || code == LV_EVENT_DELETE) {
        if(gyro_record_timer) { lv_timer_delete(gyro_record_timer); gyro_record_timer = NULL; }
    }
}

static void gyro_record_screen_init(void)
{
    lv_obj_t * page = create_page_shell(&gyro_record_screen);
    create_calibration_text(page, i18n_get(I18N_MENU_GYRO_RECORD),
        80, 24, CONFIG_SCREEN_W - 120, 40, 0xFFFFFF);
    gyro_record_status_label = create_calibration_text(page, "",
        90, 84, CONFIG_SCREEN_W - 110, 140, 0x38BDF8);
    lv_obj_set_style_text_font(gyro_record_status_label, &app_font_22, 0);
    gyro_record_details_label = create_diag_label(page, 230, 72, &lv_font_montserrat_14, LINK_DIAG_COLOR_TEXT);
    lv_obj_t * hint = create_calibration_text(page, i18n_get(I18N_IMU_HINT),
        90, 306, CONFIG_SCREEN_W - 110, 90, 0xCBD5E1);
    lv_obj_set_style_text_font(hint, &app_font_22, 0);
    gyro_record_button = lv_button_create(page);
    lv_obj_set_pos(gyro_record_button, 100, 408);
    lv_obj_set_size(gyro_record_button, CONFIG_SCREEN_W - 160, 52);
    gyro_record_button_label = create_label(gyro_record_button, "", 0xFFFFFF);
    lv_obj_set_style_text_font(gyro_record_button_label, &app_font_22, 0);
    lv_obj_add_event_cb(gyro_record_button, gyro_record_click, LV_EVENT_CLICKED, NULL);
    add_left_return_hotspot(page);
    enable_screen_right_return(page);
    lv_obj_remove_flag(gyro_record_button, LV_OBJ_FLAG_EVENT_BUBBLE | LV_OBJ_FLAG_GESTURE_BUBBLE);
    lv_obj_add_event_cb(gyro_record_screen, gyro_record_event, LV_EVENT_ALL, NULL);
    gyro_record_update(NULL);
}

/* Heading, alarm and GPX settings use the same immediate-save convention as
 * the existing menus. Sliders save only on release to avoid wearing NVS. */
/* ---------- GPS连接 ---------- */

/* 字体放大后屏幕只放得下最近 4 行报文（长报文会折成两行）。 */
#define GPS_LINK_RAW_LINES 4

static void gps_link_update(lv_timer_t * timer)
{
    (void)timer;
    if(gps_link_raw_label == NULL) {
        return;
    }

    gps_link_status_t s;
    gps_link_get_status(&s);
    uint32_t idle_ms = s.idle_ms;
    char status[96];
    uint32_t color;
    if(!s.ready) {
        snprintf(status, sizeof(status), "UART2 INIT FAILED");
        color = LINK_DIAG_COLOR_ERROR;
    }
    else if(s.rx_bytes == 0) {
        snprintf(status, sizeof(status), "NO DATA - check GPS TX");
        color = LINK_DIAG_COLOR_ERROR;
    }
    else if(idle_ms > 2000) {
        snprintf(status, sizeof(status), "DATA STOPPED %lus ago", (unsigned long)(idle_ms / 1000U));
        color = LINK_DIAG_COLOR_ERROR;
    }
    else if(!s.locked) {
        snprintf(status, sizeof(status), "Scanning baud / no valid NMEA");
        color = LINK_DIAG_COLOR_WARN;
    }
    else if(s.fix_valid) {
        snprintf(status, sizeof(status), "LINK OK, FIX OK");
        color = LINK_DIAG_COLOR_OK;
    }
    else {
        snprintf(status, sizeof(status), "LINK OK, NO FIX (searching)");
        color = LINK_DIAG_COLOR_WARN;
    }
    set_diag_status(gps_link_status_label, status, color);

    char info[256];
    int n = snprintf(info, sizeof(info),
                     "UART2 %lu  RX%d TX%d\n"
                     "Bytes %lu  NMEA %lu/%lu\n"
                     "RMC %c  Use %d  GP %d  BD %d",
                     (unsigned long)s.baud, s.rx_pin, s.tx_pin,
                     (unsigned long)s.rx_bytes, (unsigned long)s.nmea_lines,
                     (unsigned long)s.rx_lines,
                     s.rmc_status ? s.rmc_status : '-',
                     (int)s.used_sat, (int)s.gps_vis_sat, (int)s.beidou_vis_sat);
    if(n > 0 && (size_t)n < sizeof(info) && s.fix_valid) {
        snprintf(info + n, sizeof(info) - (size_t)n, "\n%.5f, %.5f",
                 (double)s.latitude, (double)s.longitude);
    }
    lv_label_set_text(gps_link_info_label, info);

    static char raw[GPS_LINK_RAW_LINES * 100];
    if(gps_link_get_recent_lines(raw, sizeof(raw), GPS_LINK_RAW_LINES) == 0) {
        snprintf(raw, sizeof(raw), "(no data received)");
    }
    lv_label_set_text(gps_link_raw_label, raw);
}

static void gps_link_screen_event(lv_event_t * e)
{
    if(!diag_screen_event_is_self(e)) {
        return;
    }
    lv_event_code_t code = lv_event_get_code(e);
    if(code == LV_EVENT_SCREEN_LOADED) {
        gps_link_update(NULL);
        if(gps_link_timer == NULL) {
            gps_link_timer = lv_timer_create(gps_link_update, 200, NULL);
        }
    }
    else if(code == LV_EVENT_SCREEN_UNLOADED || code == LV_EVENT_DELETE) {
        if(gps_link_timer != NULL) {
            lv_timer_delete(gps_link_timer);
            gps_link_timer = NULL;
        }
    }
}

static void gps_link_screen_init(void)
{
    lv_obj_t * page = create_page_shell(&gps_link_screen);
    create_calibration_text(page, i18n_get(I18N_MENU_GPS_LINK), 60, 6, 340, 40, 0xFFFFFF);
    gps_link_status_label = create_diag_label(page, 76, 32, &lv_font_montserrat_22, LINK_DIAG_COLOR_WARN);
    gps_link_info_label = create_diag_label(page, 112, 108, &lv_font_montserrat_22, LINK_DIAG_COLOR_TEXT);
    gps_link_raw_label = create_diag_label(page, 228, CONFIG_SCREEN_H - 234,
                                           &lv_font_montserrat_14, 0x38BDF8);
    add_left_return_hotspot(page);
    enable_screen_right_return(page);
    lv_obj_add_event_cb(gps_link_screen, gps_link_screen_event, LV_EVENT_ALL, NULL);
}
enum { OBD_VISIBLE = 10 };
static struct {
    lv_obj_t *title, *name, *ble, *ecu, *version, *protocol, *version_key, *protocol_key;
    lv_obj_t *tx, *rx, *hold, *empty, *cmd[OBD_VISIBLE], *reply[OBD_VISIBLE];
    lv_timer_t *timer;
    elm_history_t history;
    uint32_t session;
    int offset;
    bool paused;
    lv_point_t start;
} monitor;

static void obd_text(lv_obj_t *label, const char *value)
{
    if(strcmp(lv_label_get_text(label), value)) lv_label_set_text(label, value);
}

static void obd_status(lv_obj_t *label, const char *prefix, const char *state, uint32_t color)
{
    char text[64];
    snprintf(text, sizeof text, "%s  %s", prefix, state);
    if(strcmp(lv_label_get_text(label), text)) {
        lv_label_set_text(label, text);
        lv_obj_set_style_text_color(label, lv_color_hex(color), 0);
    }
}

static void obd_update(lv_timer_t *timer)
{
    (void)timer;
    elm_link_t link;
    elm_diag_read(&link, monitor.paused ? NULL : &monitor.history);
    if(link.session != monitor.session) {
        if(monitor.paused) elm_diag_read(&link, &monitor.history);
        monitor.session = link.session;
        monitor.paused = false;
        monitor.offset = 0;
    }
    uint32_t now = esp_timer_get_time() / 1000;
    bool live = elm_ecu_live(&link, now);
    bool waiting = !link.responded && now - link.connected_at < 3500;
    obd_text(monitor.name, link.connected && link.name[0] ? link.name : "--");
    obd_status(monitor.ble, i18n_get_language()==I18N_LANGUAGE_ZH_CN ? i18n_get(I18N_MENU_BLE) : "BLE",
               i18n_get(link.connected ? I18N_RAD_ONLINE : I18N_RAD_READY),
               link.connected ? LINK_DIAG_COLOR_OK : LINK_DIAG_COLOR_ERROR);
    obd_status(monitor.ecu, "ECU", !link.connected ? "--" :
               i18n_get(live ? I18N_RAD_ONLINE : waiting ? I18N_OBD_WAIT : I18N_OBD_NO_REPLY),
               live ? LINK_DIAG_COLOR_OK : waiting || !link.connected ? LINK_DIAG_COLOR_WARN : LINK_DIAG_COLOR_ERROR);
    obd_text(monitor.version, link.connected && link.version[0] ? link.version : "--");
    obd_text(monitor.protocol, link.connected && link.protocol[0] ? link.protocol : "--");
    obd_text(monitor.hold, i18n_get(monitor.paused ? I18N_OBD_RESUME : I18N_OBD_HOLD));
    obd_text(monitor.empty, monitor.history.count ? "" : i18n_get(I18N_OBD_EMPTY));
    int first = LV_MAX(0, (int)monitor.history.count - OBD_VISIBLE - monitor.offset);
    for(int i=0; i<OBD_VISIBLE; ++i) {
        const elm_line_t *row = elm_history_at(&monitor.history, first+i);
        obd_text(monitor.cmd[i], row ? row->command : "");
        obd_text(monitor.reply[i], row ? row->reply : "");
    }
}

static void obd_move(int delta)
{
    int limit = LV_MAX(0, (int)monitor.history.count - OBD_VISIBLE);
    monitor.offset = LV_CLAMP(0, monitor.offset + delta, limit);
    monitor.paused = true;
    obd_update(NULL);
}

static void obd_toggle(lv_event_t *e)
{
    (void)e;
    monitor.paused = !monitor.paused;
    monitor.offset = 0;
    obd_update(NULL);
}

static void obd_drag(lv_event_t *e)
{
    lv_point_t p;
    lv_indev_get_point(lv_indev_active(), &p);
    if(lv_event_get_code(e)==LV_EVENT_PRESSED) monitor.start = p;
    else {
        int dy = p.y - monitor.start.y;
        if(LV_ABS(dy)>36 && LV_ABS(dy)>LV_ABS(p.x - monitor.start.x)) obd_move(dy/29);
    }
}

static void obd_screen_event(lv_event_t *e)
{
    if(!diag_screen_event_is_self(e)) return;
    lv_event_code_t code = lv_event_get_code(e);
    if(code == LV_EVENT_SCREEN_LOAD_START) {
        monitor.paused = false;
        monitor.offset = 0;
        obd_text(monitor.title, i18n_get(I18N_MENU_OBD_LINK));
        obd_text(monitor.version_key, i18n_get(I18N_OBD_VERSION));
        obd_text(monitor.protocol_key, i18n_get(I18N_OBD_PROTOCOL));
        obd_text(monitor.tx, i18n_get(I18N_OBD_TX));
        obd_text(monitor.rx, i18n_get(I18N_OBD_RX));
        obd_update(NULL);
        if(!monitor.timer) monitor.timer = lv_timer_create(obd_update, 140, NULL);
    } else if(code == LV_EVENT_SCREEN_UNLOADED || code == LV_EVENT_DELETE) {
        if(monitor.timer) lv_timer_delete(monitor.timer);
        monitor.timer = NULL;
    }
}

static lv_obj_t *obd_label(lv_obj_t *parent, int x, int y, int w, const lv_font_t *font, uint32_t color)
{
    lv_obj_t *label = create_calibration_text(parent, "", x, y, w, 32, color);
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_LEFT, 0);
    lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_CLIP);
    return label;
}

static void obd_link_screen_init(void)
{
    lv_obj_t *page = create_page_shell(&obd_link_screen);
    const uint32_t cyan = 0x46E5ED, muted = 0x9CAFC5;
    monitor.title = obd_label(page, 14, 5, 205, config_font(), 0xFFFFFF);
    lv_obj_set_height(monitor.title, 38);
    monitor.name = obd_label(page, 222, 9, 160, &app_font_22, cyan);
    monitor.ble = obd_label(page, 14, 44, 180, &app_font_22, muted);
    monitor.ecu = obd_label(page, 288, 44, 178, &app_font_22, muted);
    lv_obj_set_style_text_align(monitor.ecu, LV_TEXT_ALIGN_RIGHT, 0);
    monitor.version_key = obd_label(page, 14, 77, 108, &app_font_22, muted);
    monitor.protocol_key = obd_label(page, 14, 109, 108, &app_font_22, muted);
    monitor.version = obd_label(page, 122, 77, 344, &lv_font_montserrat_22, 0xFFFFFF);
    monitor.protocol = obd_label(page, 122, 109, 344, &lv_font_montserrat_22, 0xFFFFFF);
    lv_label_set_long_mode(monitor.name, LV_LABEL_LONG_MODE_SCROLL_CIRCULAR);
    lv_label_set_long_mode(monitor.version, LV_LABEL_LONG_MODE_SCROLL_CIRCULAR);
    lv_label_set_long_mode(monitor.protocol, LV_LABEL_LONG_MODE_SCROLL_CIRCULAR);
    monitor.tx = obd_label(page, 14, 149, 120, &app_font_22, muted);
    monitor.rx = obd_label(page, 143, 149, 206, &app_font_22, muted);
    monitor.hold = obd_label(page, 363, 141, 103, &app_font_22, cyan);
    lv_obj_set_height(monitor.hold, 41);
    lv_obj_set_style_bg_color(monitor.hold, lv_color_hex(0x12383D), 0);
    lv_obj_set_style_bg_opa(monitor.hold, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(monitor.hold, 10, 0);
    lv_obj_set_style_pad_top(monitor.hold, 7, 0);
    lv_obj_set_style_text_align(monitor.hold, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_add_flag(monitor.hold, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(monitor.hold, obd_toggle, LV_EVENT_CLICKED, NULL);

    lv_obj_t *log = lv_obj_create(page);
    lv_obj_remove_style_all(log);
    lv_obj_set_pos(log, 0, 188);
    lv_obj_set_size(log, 480, 292);
    lv_obj_remove_flag(log, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(log, obd_drag, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(log, obd_drag, LV_EVENT_RELEASED, NULL);
    monitor.empty = obd_label(log, 105, 102, 366, &app_font_22, muted);
    for(int i=0; i<OBD_VISIBLE; ++i) {
        monitor.cmd[i] = obd_label(log, 14, i*29, 127, &lv_font_montserrat_22, cyan);
        monitor.reply[i] = obd_label(log, 143, i*29, 332, &lv_font_montserrat_22, LINK_DIAG_COLOR_TEXT);
    }
    add_left_return_hotspot(page);
    enable_screen_right_return(page);
    lv_obj_add_event_cb(obd_link_screen, obd_screen_event, LV_EVENT_ALL, NULL);
}

static void setting_slider_label(config_save_item_t item, int value)
{
    if(item == CONFIG_SAVE_TRACK_INTERVAL) {
        lv_label_set_text_fmt(track_interval_label, i18n_get(I18N_TRACK_INTERVAL_FMT),
                              (unsigned long)track_recorder_interval_seconds((uint8_t)value));
    }
    else {
        i18n_text_id_t id = I18N_PITCH_LIMIT_FMT;
        if(item==CONFIG_SAVE_ROLL_LIMIT) id=I18N_ROLL_LIMIT_FMT;
        if(item==CONFIG_SAVE_SLOPE_ROLL) id=I18N_ALARM_SIDE_FMT;
        lv_label_set_text_fmt(limit_labels[item],i18n_get(id),(unsigned)value*5);
    }
}

static int slider_step(config_save_item_t item)
{
    return item==CONFIG_SAVE_TRACK_INTERVAL ? 1 : 5;
}

static void setting_slider_event(lv_event_t * e)
{
    lv_event_code_t code = lv_event_get_code(e);
    if(code != LV_EVENT_VALUE_CHANGED && code != LV_EVENT_RELEASED && code != LV_EVENT_PRESS_LOST) return;
    lv_obj_t * slider = lv_event_get_target(e);
    config_save_item_t item = (config_save_item_t)(intptr_t)lv_event_get_user_data(e);
    int value = lv_slider_get_value(slider);
    if(code != LV_EVENT_VALUE_CHANGED) {
        uint8_t saved = (uint8_t)(value * slider_step(item));
        if(!config_save_set(item, saved)) {
            value = config_save_get(item);
            value /= slider_step(item);
            lv_slider_set_value(slider, value, LV_ANIM_OFF);
        }
    }
    setting_slider_label(item, value);
}

static lv_obj_t * create_setting_slider(lv_obj_t * page, int y, config_save_item_t item)
{
    lv_obj_t * slider = lv_slider_create(page);
    lv_obj_set_pos(slider, 100, y);
    lv_obj_set_size(slider, CONFIG_SCREEN_W - 180, 18);
    lv_obj_set_style_pad_ver(slider, 18, LV_PART_KNOB);
    lv_slider_set_range(slider, 0, item == CONFIG_SAVE_TRACK_INTERVAL ? CONFIG_TRACK_INTERVAL_COUNT - 1 : 9);
    int value = config_save_get(item);
    value /= slider_step(item);
    lv_slider_set_value(slider, value, LV_ANIM_OFF);
    lv_obj_add_event_cb(slider, setting_slider_event, LV_EVENT_ALL, (void *)(intptr_t)item);
    setting_slider_label(item, value);
    return slider;
}

static void source_screen_init(void)
{
    lv_obj_t *page=create_page_shell(&source_screen);
    create_option_label(page,i18n_get(I18N_MENU_SPEED_SOURCE),40,202);
    source_list=create_option_list(page,"GPS","OBD",280,160,CONFIG_SAVE_SPEED_SOURCE);
    add_left_return_hotspot(page);
    enable_screen_right_return(page);
}

static void page_changed(lv_event_t *event)
{
    lv_obj_t *box=lv_event_get_target(event);
    config_save_item_t key=(config_save_item_t)(intptr_t)lv_event_get_user_data(event);
    bool enable=lv_obj_has_state(box,LV_STATE_CHECKED);
    bool any=false;
    for(int i=0;i<check_count;i++) any |= lv_obj_has_state(checks[i],LV_STATE_CHECKED);
    if(!any || !config_save_set(key,enable))
        lv_obj_set_state(box,LV_STATE_CHECKED,config_save_get(key));
    else audio_beep_play();
}

static void pages_screen_init(void)
{
    lv_obj_t *page=create_page_shell(&pages_screen);
    create_calibration_text(page,i18n_get(I18N_MENU_PAGES),60,38,360,44,0xFFFFFF);
    check_count=0;
    for(int i=0;i<10;i++){
        if(!gfx_page_available(i)) continue;
        config_save_item_t key=CONFIG_SAVE_PAGE_FIRST+i;
        lv_obj_t *box=lv_checkbox_create(page);
        lv_checkbox_set_text_static(box,i18n_get(I18N_PAGE_ATT+i));
        lv_obj_set_style_text_font(box,&app_font_22,0);
        lv_obj_set_style_text_color(box,lv_color_white(),0);
        lv_obj_set_style_pad_all(box,9,0);
        lv_obj_set_size(box,172,50);
        lv_obj_set_style_text_font(box,&lv_font_montserrat_28,LV_PART_INDICATOR);
        lv_obj_set_pos(box,82+179*(check_count%2),94+70*(check_count/2));
        lv_obj_set_state(box,LV_STATE_CHECKED,config_save_get(key));
        lv_obj_add_event_cb(box,page_changed,LV_EVENT_VALUE_CHANGED,(void*)(intptr_t)key);
        checks[check_count++]=box;
    }
    add_left_return_hotspot(page);
    enable_screen_right_return(page);
}

static void heading_screen_init(void)
{
    lv_obj_t * page = create_page_shell(&heading_screen);
    create_option_label(page, i18n_get(I18N_MENU_HEADING_DISPLAY), 40, 202);
    heading_list = create_option_list(page, "IMU",
        i18n_get(I18N_HEADING_GPS), 280, 160, CONFIG_SAVE_HEADING_SOURCE);
    add_left_return_hotspot(page);
    enable_screen_right_return(page);
}


static void alarm_enable_event(lv_event_t *e)
{
    lv_obj_t *sw=lv_event_get_target(e);
    config_save_item_t key=(config_save_item_t)(intptr_t)lv_event_get_user_data(e);
    if(!config_save_set(key,lv_obj_has_state(sw,LV_STATE_CHECKED)))
        lv_obj_set_state(sw,LV_STATE_CHECKED,config_save_get(key)!=0);
    audio_beep_play();
}

static lv_obj_t *alert_switch(lv_obj_t *page, int y, i18n_text_id_t text, config_save_item_t key)
{
    bool drive=key==CONFIG_SAVE_SPEED_ENABLE || key==CONFIG_SAVE_RPM_ENABLE;
    int center=key==CONFIG_SAVE_SPEED_ENABLE?144:336;
    lv_obj_t *title=create_calibration_text(page,i18n_get(text),drive?center-88:65,
                                            drive?y+3:y,drive?120:250,40,0xFFFFFF);
    if(drive) lv_obj_set_style_text_font(title,&app_font_22,0);
    lv_obj_t *sw=lv_switch_create(page);
    lv_obj_set_pos(sw,drive?center+36:337,y);
    lv_obj_set_size(sw,drive?52:62,34);
    if(config_save_get(key)) lv_obj_add_state(sw,LV_STATE_CHECKED);
    lv_obj_add_event_cb(sw,alarm_enable_event,LV_EVENT_VALUE_CHANGED,(void *)(intptr_t)key);
    return sw;
}

// Configure after the page enables bubbling, so a diagonal drag stays
// captured by its original slider, even outside the track.
static void vertical_alarm_slider(lv_obj_t *slider,int center,bool range)
{
    lv_slider_set_orientation(slider,LV_SLIDER_ORIENTATION_VERTICAL);
    lv_obj_set_pos(slider,center-9,range?184:216);
    lv_obj_set_size(slider,18,range?206:204);
    lv_obj_set_style_pad_hor(slider,10,LV_PART_KNOB);
    lv_obj_set_style_pad_ver(slider,range?2:6,LV_PART_KNOB);
    lv_obj_set_ext_click_area(slider,26);
    lv_obj_add_flag(slider,LV_OBJ_FLAG_PRESS_LOCK);
    lv_obj_remove_flag(slider,LV_OBJ_FLAG_EVENT_BUBBLE | LV_OBJ_FLAG_GESTURE_BUBBLE |
                              LV_OBJ_FLAG_SCROLL_CHAIN_VER | LV_OBJ_FLAG_SCROLL_CHAIN_HOR);
}

static lv_obj_t *limit_control(lv_obj_t *page,int center,config_save_item_t key)
{
    limit_labels[key]=create_calibration_text(page,"",center-95,156,190,40,0xFFFFFF);
    lv_obj_set_style_text_font(limit_labels[key],&app_font_22,0);
    return create_setting_slider(page,216,key);
}

// Touch drags either knob. The hardware keys focus the two numeric values
// separately, using the same range validation and release-to-save path.
static void drive_range_event(lv_event_t *e)
{
    lv_event_code_t code=lv_event_get_code(e);
    if(code!=LV_EVENT_VALUE_CHANGED && code!=LV_EVENT_RELEASED && code!=LV_EVENT_PRESS_LOST) return;
    bool rpm=(intptr_t)lv_event_get_user_data(e)!=0;
    lv_obj_t *slider=lv_event_get_target(e);
    config_save_item_t start=rpm?CONFIG_SAVE_RPM_HUNDREDS:CONFIG_SAVE_SPEED_LIMIT;
    config_save_item_t end=rpm?CONFIG_SAVE_RPM_END_HUNDREDS:CONFIG_SAVE_SPEED_END;
    int scale=rpm?1:5, gap=rpm?10:4;
    int saved_lo=config_save_get(start)/scale, saved_hi=config_save_get(end)/scale;
    int lo=lv_slider_get_left_value(slider), hi=lv_slider_get_value(slider);
    if(hi-lo<gap){
        if(lo!=saved_lo) lo=hi-gap;
        else hi=lo+gap;
    }
    if(code!=LV_EVENT_VALUE_CHANGED){
        if(lo!=saved_lo && !config_save_set(start,lo*scale)) lo=saved_lo;
        if(hi!=saved_hi && !config_save_set(end,hi*scale)) hi=saved_hi;
    }
    lv_slider_set_value(slider,hi,LV_ANIM_OFF);
    lv_slider_set_start_value(slider,lo,LV_ANIM_OFF);
    lv_obj_t **label=controls[DRIVE]+(rpm?4:1);
    const char *fmt=rpm?"%d RPM":"%d km/h";
    lv_label_set_text_fmt(label[0],fmt,lo*(rpm?100:5));
    lv_label_set_text_fmt(label[1],fmt,hi*(rpm?100:5));
}

static void drive_range_create(lv_obj_t *page,bool rpm)
{
    int center=rpm?336:144;
    lv_obj_t **label=controls[DRIVE]+(rpm?4:1);
    for(int i=0;i<2;i++){
        label[i]=create_calibration_text(page,"",center-69,i?132:414,138,32,i?0xFFB340:0x00FFFF);
        lv_obj_set_style_text_font(label[i],&lv_font_montserrat_22,0);
    }
    lv_obj_t *slider=drive_sliders[rpm]=lv_slider_create(page);
    lv_slider_set_mode(slider,LV_SLIDER_MODE_RANGE);
    lv_slider_set_range(slider,rpm?10:4,rpm?70:48);
    lv_slider_set_value(slider,rpm?config_save_get(CONFIG_SAVE_RPM_END_HUNDREDS):
                                   config_save_get(CONFIG_SAVE_SPEED_END)/5,LV_ANIM_OFF);
    lv_slider_set_start_value(slider,rpm?config_save_get(CONFIG_SAVE_RPM_HUNDREDS):
                                         config_save_get(CONFIG_SAVE_SPEED_LIMIT)/5,LV_ANIM_OFF);
    lv_obj_add_event_cb(slider,drive_range_event,LV_EVENT_ALL,(void *)(intptr_t)rpm);
    lv_obj_send_event(slider,LV_EVENT_VALUE_CHANGED,NULL);
}

static void alarm_screen_init(void)
{
    const i18n_text_id_t titles[]={I18N_ALARM_AIR,I18N_ALARM_CAR,I18N_ALARM_DRIVE,I18N_VOICE_SYSTEM,I18N_VOICE_MAP};
    for(int g=0;g<GROUP_COUNT;g++){
        lv_obj_t *page=create_page_shell(&alarm_pages[g]);
        lv_obj_t **c=controls[g];
        create_calibration_text(page,i18n_get(titles[g]),60,35,360,42,0x00FFFF);
        if(g==AIR || g==SLOPE){
            c[0]=alert_switch(page,104,I18N_ALARM_ENABLE,g==AIR?CONFIG_SAVE_ALARM_ENABLE:CONFIG_SAVE_SLOPE_ENABLE);
            c[1]=limit_control(page,144,g==AIR?CONFIG_SAVE_PITCH_LIMIT:CONFIG_SAVE_SLOPE_PITCH);
            c[2]=limit_control(page,336,g==AIR?CONFIG_SAVE_ROLL_LIMIT:CONFIG_SAVE_SLOPE_ROLL);
        } else if(g==DRIVE){
            c[0]=alert_switch(page,84,I18N_VOICE_SPEED,CONFIG_SAVE_SPEED_ENABLE);
            drive_range_create(page,false);
            c[3]=alert_switch(page,84,I18N_VOICE_RPM,CONFIG_SAVE_RPM_ENABLE);
            drive_range_create(page,true);
        } else if(g==POWER_AUDIO){
            c[0]=alert_switch(page,125,I18N_VOICE_START,CONFIG_SAVE_START_SOUND);
            c[1]=alert_switch(page,219,I18N_VOICE_OFF,CONFIG_SAVE_OFF_SOUND);
            c[2]=alert_switch(page,313,I18N_VOICE_PLUG,CONFIG_SAVE_PLUG_SOUND);
        } else {
            c[0]=alert_switch(page,135,I18N_VOICE_MODE,CONFIG_SAVE_MAP_SOUND);
            c[1]=alert_switch(page,229,I18N_VOICE_FIX,CONFIG_SAVE_FIX_SOUND);
            create_calibration_text(page,i18n_get(I18N_VOICE_REPEAT),80,306,320,90,0xCBD5E1);
        }
        add_left_return_hotspot(page);
        enable_screen_right_return(page);
        if(g==AIR || g==SLOPE || g==DRIVE){
            for(int i=0;i<2;i++)
                vertical_alarm_slider(g==DRIVE?drive_sliders[i]:c[1+i],i?336:144,g==DRIVE);
        }
    }
}

static void track_manual_event(lv_event_t * e)
{
    if(lv_event_get_code(e) != LV_EVENT_CLICKED || config_save_get(CONFIG_SAVE_TRACK_MODE) != TRACK_MANUAL) return;
    track_recorder_set_manual(!track_recorder_manual_active());
    track_screen_update(NULL);
    audio_beep_play();
}

static void track_screen_update(lv_timer_t * timer)
{
    (void)timer;
    bool automatic = config_save_get(CONFIG_SAVE_TRACK_MODE) == TRACK_AUTO;
    lv_label_set_text(track_hint_label, i18n_get(automatic ? I18N_TRACK_AUTO_HINT : I18N_TRACK_MANUAL_HINT));
    lv_label_set_text(track_manual_label, i18n_get(track_recorder_manual_active() ? I18N_TRACK_STOP : I18N_TRACK_START));
    if(automatic) lv_obj_add_state(track_manual_button, LV_STATE_DISABLED);
    else lv_obj_remove_state(track_manual_button, LV_STATE_DISABLED);
    track_status_t status = track_recorder_status();
    static const i18n_text_id_t states[] = {I18N_TRACK_STOPPED, I18N_TRACK_WAIT_GPS,
        I18N_TRACK_RECORDING, I18N_TRACK_SD_ERROR, I18N_TRACK_TASK_ERROR};
    lv_label_set_text_fmt(track_status_label, i18n_get(I18N_TRACK_STATUS_FMT),
        i18n_get(states[status.state]), (unsigned long)status.elapsed_s, (unsigned long)status.points);
}

static void track_screen_event(lv_event_t * e)
{
    if(lv_event_get_target(e) != track_screen) return;
    lv_event_code_t code = lv_event_get_code(e);
    if(code == LV_EVENT_SCREEN_LOADED) {
        track_screen_update(NULL);
        if(!track_timer) track_timer = lv_timer_create(track_screen_update, 500, NULL);
    }
    else if(code == LV_EVENT_SCREEN_UNLOADED || code == LV_EVENT_DELETE) {
        if(track_timer) { lv_timer_delete(track_timer); track_timer = NULL; }
    }
}

static void track_screen_init(void)
{
    lv_obj_t * page = create_page_shell(&track_screen);
    create_calibration_text(page, i18n_get(I18N_MENU_TRACK_RECORDING),
                            80, 12, CONFIG_SCREEN_W - 120, 36, 0xFFFFFF);
    create_option_label(page, i18n_get(I18N_TRACK_MODE), 95, 65);
    track_mode_list = create_option_list(page, i18n_get(I18N_TRACK_MANUAL), i18n_get(I18N_TRACK_AUTO),
                                         105, 152, CONFIG_SAVE_TRACK_MODE);
    track_hint_label = create_calibration_text(page, "", 85, 334, CONFIG_SCREEN_W - 110, 52, 0xCBD5E1);
    lv_obj_set_style_text_font(track_hint_label, &app_font_22, 0);
    track_interval_label = create_calibration_text(page, "", 275, 65, CONFIG_SCREEN_W - 300, 56, 0xFFFFFF);
    lv_obj_set_style_text_font(track_interval_label, &app_font_22, 0);
    track_interval_slider = create_setting_slider(page, 175, CONFIG_SAVE_TRACK_INTERVAL);
    lv_slider_set_orientation(track_interval_slider, LV_SLIDER_ORIENTATION_VERTICAL);
    lv_obj_set_pos(track_interval_slider, CONFIG_SCREEN_W - 130, 130);
    lv_obj_set_size(track_interval_slider, 18, 175);
    lv_obj_set_style_pad_ver(track_interval_slider, 8, LV_PART_KNOB);
    lv_obj_set_style_pad_hor(track_interval_slider, 18, LV_PART_KNOB);
    track_manual_button = lv_button_create(page);
    lv_obj_set_pos(track_manual_button, 100, 392);
    lv_obj_set_size(track_manual_button, CONFIG_SCREEN_W - 180, 32);
    track_manual_label = create_label(track_manual_button, "", 0xFFFFFF);
    lv_obj_set_style_text_font(track_manual_label, &app_font_22, 0);
    lv_obj_add_event_cb(track_manual_button, track_manual_event, LV_EVENT_CLICKED, NULL);
    track_status_label = create_calibration_text(page, "", 85, 428, CONFIG_SCREEN_W - 110, 52, 0x38BDF8);
    lv_obj_set_style_text_font(track_status_label, &app_font_22, 0);
    track_screen_update(NULL);
    add_left_return_hotspot(page);
    enable_screen_right_return(page);
    /* A drag starting on the interval control belongs to that control, even
     * if the finger drifts sideways. Keep return gestures on the page itself. */
    lv_obj_remove_flag(track_interval_slider, LV_OBJ_FLAG_EVENT_BUBBLE | LV_OBJ_FLAG_GESTURE_BUBBLE);
    lv_obj_add_event_cb(track_screen, track_screen_event, LV_EVENT_ALL, NULL);
}


static void sd_browser_screen_init(void)
{
    lv_obj_t * page = create_page_shell(&sd_browser_screen);
    sd_browser_ui_init(sd_browser_screen, page);
    add_left_return_hotspot(page);
    enable_screen_right_return(page);
}

static void sound_screen_init(void)
{
    lv_obj_t * page = create_page_shell(&sound_screen);
    create_option_label(page, i18n_get(I18N_BEEP_VOLUME), 270, 52);
    sound_volume_panel = create_sound_volume_slider(page, 280, 180, 250);

    create_option_label(page, i18n_get(I18N_BEEP_ENABLE), 40, 52);
    sound_beep_enable_list = create_option_list(page, i18n_get(I18N_BEEP_OFF), i18n_get(I18N_BEEP_ON),
                                                50, 250, CONFIG_SAVE_BEEP_ENABLE);

    add_left_return_hotspot(page);
    enable_screen_right_return(page);
}

static void screen_setting_screen_init(void)
{
    char pressure_text[7];

    lv_obj_t * page = create_page_shell(&screen_setting_screen);
    create_option_label(page, i18n_get(I18N_MENU_PRESSURE_SETTINGS), 40, 112);
    pressure_input = create_input_box(page, 280, 112);
    snprintf(pressure_text, sizeof(pressure_text), "%lu", (unsigned long)config_save_get_pressure());
    lv_textarea_set_text(pressure_input, pressure_text);
    pressure_input_editing = false;
    create_pressure_keypad(page);
    add_left_return_hotspot(page);
    enable_screen_right_return(page);
}

static void show_menu_level(int category)
{
    /* Cancel scrolling before changing the row mapping. */
    lv_anim_delete(menu_list, menu_scroll_anim_cb);
    menu_snap_animating = false;
    pending_snap_menu = -1;
    if(current_category < 0) selected_category = selected_menu;
    else category_selection[current_category] = selected_menu;
    current_category = category;
    for(int i = 0; i < MENU_ROW_COUNT; ++i)
        title_bitmaps[i][0].width = title_bitmaps[i][1].width = 0;
    selected_menu = category < 0 ? selected_category : category_selection[category];
    int restore_selection = selected_menu;

    for(int i = 0; i < MENU_ROW_COUNT; i++) {
        if(i >= visible_menu_count()) {
            lv_obj_add_flag(menu_buttons[i], LV_OBJ_FLAG_HIDDEN);
            continue;
        }
        lv_obj_remove_flag(menu_buttons[i], LV_OBJ_FLAG_HIDDEN);
        const config_menu_item_t * item = visible_menu_item(i);
        const char *title=i18n_get(item->title_id);
        // Most labels fit even the smallest card. Their glyph layout is
        // independent of card size. Retain circular scrolling for long titles.
        lv_point_t text_size;
        lv_text_get_size(&text_size,title,config_font(),0,0,LV_COORD_MAX,LV_TEXT_FLAG_NONE);
        menu_short_title[i]=text_size.x<=CONFIG_MENU_INACTIVE_W-menu_title_x(CONFIG_MENU_INACTIVE_H)-10;
        lv_label_set_text(menu_text_labels[i], title);
        apply_menu_style(i);
    }
    lv_obj_set_y(menu_spacer, CONFIG_MENU_CENTER_Y + (visible_menu_count() - 1) * CONFIG_MENU_GAP
                 + CONFIG_MENU_CENTER_Y - 1);
    /* Layout must reflect the new visible rows before clamping the scroll. */
    lv_obj_update_layout(menu_list);
    set_active_config_screen(CONFIG_ACTIVE_MAIN);
    scroll_menu_to(restore_selection, LV_ANIM_OFF);
}

static void main_screen_init(void)
{
    config_main_screen = lv_obj_create(NULL);
    prepare_config_root(config_main_screen);
    lv_obj_add_event_cb(config_main_screen, main_right_return_event, LV_EVENT_ALL, NULL);
    lv_obj_t * page = create_config_content(config_main_screen, menu_background(), CONFIG_MAIN_BG_OPA);

    menu_list = lv_obj_create(page);
    lv_obj_remove_style_all(menu_list);
    lv_obj_add_event_cb(page, menu_background_draw, LV_EVENT_DRAW_MAIN | LV_EVENT_PREPROCESS, NULL);
    lv_obj_set_size(menu_list, CONFIG_MENU_VIEW_W, CONFIG_MENU_VIEW_H);
    lv_obj_align(menu_list, LV_ALIGN_TOP_MID, 0, CONFIG_MENU_VIEW_Y);
    lv_obj_set_ext_click_area(menu_list, (CONFIG_SCREEN_W - CONFIG_MENU_VIEW_W) / 2);
    lv_obj_set_scroll_dir(menu_list, LV_DIR_VER);
    lv_obj_add_flag(menu_list, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(menu_list, LV_OBJ_FLAG_SCROLL_ELASTIC);
    lv_obj_set_scrollbar_mode(menu_list, LV_SCROLLBAR_MODE_OFF);
    lv_obj_add_event_cb(menu_list, main_scroll_event, LV_EVENT_ALL, NULL);
    lv_obj_add_event_cb(menu_list, remember_scroll_y, LV_EVENT_DRAW_MAIN, NULL);

    for(int i = 0; i < MENU_ROW_COUNT; i++) {
        lv_obj_t * btn = lv_button_create(menu_list);
        menu_buttons[i] = btn;
        lv_obj_remove_style_all(btn);
        lv_obj_set_pos(btn, 130, CONFIG_MENU_CENTER_Y + i * CONFIG_MENU_GAP);
        lv_obj_remove_flag(btn, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_event_cb(btn, main_menu_click_event, LV_EVENT_ALL, (void *)(intptr_t)i);

        lv_obj_add_event_cb(btn, menu_card_cover, LV_EVENT_COVER_CHECK, NULL);
        lv_obj_add_event_cb(btn, menu_card_draw, LV_EVENT_DRAW_MAIN | LV_EVENT_PREPROCESS, (void *)(intptr_t)i);
        lv_obj_add_event_cb(btn, draw_menu_icon, LV_EVENT_DRAW_MAIN, (void *)(intptr_t)i);
        lv_obj_t * label = lv_label_create(btn);
        menu_text_labels[i] = label;
        lv_obj_add_event_cb(label, menu_title_draw, LV_EVENT_DRAW_MAIN | LV_EVENT_PREPROCESS, (void *)(intptr_t)i);
        lv_obj_add_event_cb(label, menu_title_draw, LV_EVENT_DRAW_MAIN_END, (void *)(intptr_t)i);
    }

    lv_obj_t * spacer = lv_obj_create(menu_list);
    menu_spacer = spacer;
    lv_obj_remove_style_all(spacer);
    lv_obj_set_size(spacer, 1, 1);
    lv_obj_set_pos(spacer, 0,
                   CONFIG_MENU_CENTER_Y + (MENU_ROW_COUNT - 1) * CONFIG_MENU_GAP
                   + CONFIG_MENU_CENTER_Y - 1);

    /* Keep the invisible return strip above the upper row's touch area. */
    lv_obj_t * return_hotspot = add_top_return_hotspot(page);
    lv_obj_set_height(return_hotspot,
                      CONFIG_MENU_CENTER_Y - CONFIG_MENU_GAP - CONFIG_MENU_INACTIVE_H / 2);
    enable_child_gesture_bubble(page);
    lv_obj_add_event_cb(page, main_right_return_event, LV_EVENT_ALL, NULL);
    show_menu_level(current_category);
}

static void animate_menu_level(int category)
{
    // The old pixels are saved, so we can reuse the same list and buttons.
    lvgl_menu_slide_begin(category<0);
    show_menu_level(category);
}

void configlvgl_show_main(void)
{
    if(config_main_screen == NULL) {
        main_screen_init();
    }
    lvgl_menu_slide_begin(true);
    show_menu_level(-1);
    lv_screen_load(config_main_screen);
    scroll_menu_to(selected_menu, LV_ANIM_OFF);
}

void configlvgl_show_main_immediate(void)
{
    if(config_main_screen == NULL) {
        main_screen_init();
    }
    show_menu_level(-1);
    lv_screen_load(config_main_screen);
    scroll_menu_to(selected_menu, LV_ANIM_OFF);
}

void configlvgl_button_next(void)
{
    if(active_config_screen == CONFIG_ACTIVE_OBD_LINK) { obd_move(-5); return; }
    if(active_config_screen == CONFIG_ACTIVE_SD_BROWSER) { sd_browser_ui_move(1); return; }
    if(active_config_screen == CONFIG_ACTIVE_MAIN) {
        audio_beep_play();
        scroll_menu_to((pending_snap_menu >= 0 ? pending_snap_menu : selected_menu) + 1, LV_ANIM_ON);
        return;
    }

    adjust_focused_config_value(1);
}

void configlvgl_button_prev(void)
{
    if(active_config_screen == CONFIG_ACTIVE_OBD_LINK) { obd_move(5); return; }
    if(active_config_screen == CONFIG_ACTIVE_SD_BROWSER) { sd_browser_ui_move(-1); return; }
    if(active_config_screen == CONFIG_ACTIVE_MAIN) {
        audio_beep_play();
        scroll_menu_to((pending_snap_menu >= 0 ? pending_snap_menu : selected_menu) - 1, LV_ANIM_ON);
        return;
    }

    adjust_focused_config_value(-1);
}

void configlvgl_button_confirm(void)
{
    if(active_config_screen == CONFIG_ACTIVE_OBD_LINK) { obd_toggle(NULL); return; }
    if(active_config_screen == CONFIG_ACTIVE_GYRO_RECORD) { gyro_record_toggle(); return; }
    if(active_config_screen == CONFIG_ACTIVE_SD_BROWSER) { sd_browser_ui_confirm(); return; }
    if(active_config_screen == CONFIG_ACTIVE_MAIN) {
        audio_beep_play();
        open_selected_menu();
        return;
    }

    int count = child_control_count();
    if(count <= 1) {
        return;
    }

    apply_button_focus(child_focus_obj(selected_child_control), false);
    selected_child_control = (selected_child_control + 1) % count;
    update_child_button_focus();
    audio_beep_play();
}

void configlvgl_button_return(void)
{
    if(active_config_screen == CONFIG_ACTIVE_SD_BROWSER && sd_browser_ui_back()) return;
    if(active_config_screen == CONFIG_ACTIVE_MAIN) {
        run_main_return_action(false);
        return;
    }

    run_child_return_action(false);
}

void configlvgl_ui_init(void)
{
    i18n_init((i18n_language_t)config_save_get(CONFIG_SAVE_LANGUAGE));

    lv_disp_t * dispp = lv_display_get_default();
    lv_theme_t * theme = lv_theme_default_init(dispp, lv_palette_main(LV_PALETTE_BLUE), lv_palette_main(LV_PALETTE_RED),
                                               false, config_font());
    lv_disp_set_theme(dispp, theme);

    main_screen_init();
    unit_screen_init();
    speed_range_screen_init();
    language_screen_init();
    sound_screen_init();
    screen_setting_screen_init();
    
    attitude_zero_screen_init();
    attitude_fusion_screen_init();
    fps_display_screen_init();
    battery_display_screen_init();
    brightness_screen_init();
    rotation_screen_init();
    theme_screen_init();
    gyro_link_screen_init();
    heading_screen_init();
    source_screen_init();
    pages_screen_init();
    track_screen_init();
    gps_link_screen_init();
    gyro_record_screen_init();
    
    alarm_screen_init();
    
    sd_browser_screen_init();
    lv_disp_load_scr(config_main_screen);
}

static void refresh_language_async(void * user_data)
{
    (void)user_data;
    language_refresh_pending = false;

    lv_obj_t * old_main_screen = config_main_screen;
    lv_obj_t * old_unit_screen = unit_screen;
    lv_obj_t * old_speed_range_screen = speed_range_screen;
    lv_obj_t * old_language_screen = language_screen;
    lv_obj_t * old_sound_screen = sound_screen;
    lv_obj_t * old_setting_screen = screen_setting_screen;
    lv_obj_t * old_attitude_zero_screen = attitude_zero_screen;
    lv_obj_t * old_fps_display_screen = fps_display_screen;
    lv_obj_t * old_battery_display_screen = battery_display_screen;
    lv_obj_t * old_brightness_screen = brightness_screen;
    lv_obj_t * old_rotation_screen = rotation_screen;
    lv_obj_t * old_theme_screen = theme_screen;
    lv_obj_t * old_attitude_fusion_screen = attitude_fusion_screen;
    lv_obj_t * old_gyro_link_screen = gyro_link_screen;
    lv_obj_t *old_source=source_screen, *old_pages=pages_screen;
    lv_obj_t * old_heading_screen = heading_screen;
    lv_obj_t * old_track_screen = track_screen;
    lv_obj_t * old_gps_link_screen = gps_link_screen;
    lv_obj_t * old_gyro_record_screen = gyro_record_screen;
    lv_obj_t *old_alerts[GROUP_COUNT];
    memcpy(old_alerts,alarm_pages,sizeof old_alerts);
    lv_obj_t * old_sd_browser_screen = sd_browser_screen;

    main_screen_init();
    unit_screen_init();
    speed_range_screen_init();
    language_screen_init();
    sound_screen_init();
    screen_setting_screen_init();
    
    attitude_zero_screen_init();
    attitude_fusion_screen_init();
    fps_display_screen_init();
    battery_display_screen_init();
    brightness_screen_init();
    rotation_screen_init();
    theme_screen_init();
    gyro_link_screen_init();
    heading_screen_init();
    source_screen_init();
    pages_screen_init();
    track_screen_init();
    gps_link_screen_init();
    gyro_record_screen_init();
    
    alarm_screen_init();
    
    sd_browser_screen_init();
    lv_screen_load(language_screen);
    set_active_config_screen(CONFIG_ACTIVE_LANGUAGE);

    lv_obj_delete(old_main_screen);
    lv_obj_delete(old_unit_screen);
    lv_obj_delete(old_speed_range_screen);
    lv_obj_delete(old_language_screen);
    lv_obj_delete(old_sound_screen);
    lv_obj_delete(old_setting_screen);
    
    lv_obj_delete(old_attitude_zero_screen);
    lv_obj_delete(old_fps_display_screen);
    lv_obj_delete(old_battery_display_screen);
    lv_obj_delete(old_brightness_screen);
    lv_obj_delete(old_rotation_screen);
    lv_obj_delete(old_theme_screen);
    lv_obj_delete(old_attitude_fusion_screen);
    lv_obj_delete(old_gyro_link_screen);
    lv_obj_delete(old_heading_screen);
    lv_obj_delete(old_source);
    lv_obj_delete(old_pages);
    lv_obj_delete(old_track_screen);
    lv_obj_delete(old_gps_link_screen);
    lv_obj_delete(old_gyro_record_screen);
    
    for(int g=0;g<GROUP_COUNT;g++) lv_obj_delete(old_alerts[g]);
    
    lv_obj_delete(old_sd_browser_screen);
}
