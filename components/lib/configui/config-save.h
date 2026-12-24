#ifndef CONFIG_SAVE_H
#define CONFIG_SAVE_H

#include <stdbool.h>
#include "../gyro/attitude-zero.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    CONFIG_SAVE_SPEED_UNIT = 0,
    CONFIG_SAVE_ALTITUDE_UNIT,
    CONFIG_SAVE_LANGUAGE,
    CONFIG_SAVE_ALTITUDE_SOURCE,
    CONFIG_SAVE_BEEP_ENABLE,
    CONFIG_SAVE_BEEP_VOLUME,
    CONFIG_SAVE_FPS_DISPLAY,
    CONFIG_SAVE_ATTITUDE_FUSION,
    CONFIG_SAVE_SPEED_RANGE,
    CONFIG_SAVE_HEADING_SOURCE,
    CONFIG_SAVE_PITCH_LIMIT,
    CONFIG_SAVE_ROLL_LIMIT,
    CONFIG_SAVE_TRACK_MODE,
    CONFIG_SAVE_TRACK_INTERVAL,
    CONFIG_SAVE_ALARM_ENABLE,
    CONFIG_SAVE_BATTERY_DISPLAY,
    CONFIG_SAVE_BRIGHTNESS,
    CONFIG_SAVE_ROTATION, // clockwise quarter turns relative to the factory UI
    CONFIG_SAVE_SLOPE_ENABLE, CONFIG_SAVE_SLOPE_PITCH, CONFIG_SAVE_SLOPE_ROLL,
    CONFIG_SAVE_SPEED_ENABLE, CONFIG_SAVE_SPEED_LIMIT, CONFIG_SAVE_RPM_HUNDREDS,
    CONFIG_SAVE_RPM_ENABLE, CONFIG_SAVE_START_SOUND, CONFIG_SAVE_OFF_SOUND,
    CONFIG_SAVE_PLUG_SOUND, CONFIG_SAVE_MAP_SOUND, CONFIG_SAVE_FIX_SOUND,
    CONFIG_SAVE_SPEED_END, CONFIG_SAVE_RPM_END_HUNDREDS,
    CONFIG_SAVE_MENU_THEME,
    CONFIG_SAVE_SPEED_SOURCE,
    CONFIG_SAVE_PAGE_FIRST,
    CONFIG_SAVE_ITEM_COUNT = CONFIG_SAVE_PAGE_FIRST + 10
} config_save_item_t;

enum { SPEED_GPS, SPEED_OBD };
enum { MENU_THEME_COUNT = 6 };
enum { BRIGHTNESS_MIN = 5, BRIGHTNESS_MAX = 100 };
enum { HEADING_MAGNETIC = 0, HEADING_GPS = 1 };
enum { TRACK_MANUAL = 0, TRACK_AUTO = 1 };
/* Track interval indexes: 5, 10, 30, 60, 120, 300 seconds. */
#define CONFIG_TRACK_INTERVAL_COUNT 6

typedef enum {
    KNOT = 0,
    KMH = 1
} config_speed_unit_t;

typedef enum {
    SPEED_RANGE_240 = 0,
    SPEED_RANGE_480 = 1,
    SPEED_RANGE_960 = 2
} config_speed_range_t;

typedef enum {
    METER = 0,
    FEET = 1
} config_altitude_unit_t;

typedef enum {
    CHINESE = 0,
    ENGLISH = 1
} config_language_t;

typedef enum {
    PRESSURE = 0,
    GPS = 1
} config_altitude_source_t;

/* 帧率显示：取值顺序与菜单里的选项顺序一致（第 1 项"开启"，第 2 项"不开启"）。 */
typedef enum {
    FPS_DISPLAY_ON = 0,
    FPS_DISPLAY_OFF = 1
} config_fps_display_t;

typedef enum {
    BATTERY_DISPLAY_ON = 0,
    BATTERY_DISPLAY_OFF = 1
} config_battery_display_t;

/*
 * 姿态融合：开启后使用陀螺仪积分、运动保护和静止校准；
 * 关闭只用加速度向量计算静态倾角，车辆加速度会干扰角度。
 * GPS 不再覆盖此开关。取值顺序与菜单选项顺序一致。
 */
typedef enum {
    ATTITUDE_FUSION_ON = 0,
    ATTITUDE_FUSION_OFF = 1
} config_attitude_fusion_t;

#define CONFIG_PRESSURE_DEFAULT_HPA 1013U
#define CONFIG_PRESSURE_MIN_HPA 800U
#define CONFIG_PRESSURE_MAX_HPA 1200U
#define CONFIG_BEEP_ENABLE_DEFAULT 1U
#define CONFIG_BEEP_VOLUME_DEFAULT 60U
#define CONFIG_BEEP_VOLUME_MIN 0U
#define CONFIG_BEEP_VOLUME_MAX 100U
#define CONFIG_FPS_DISPLAY_DEFAULT FPS_DISPLAY_OFF
#define CONFIG_ATTITUDE_FUSION_DEFAULT ATTITUDE_FUSION_ON
#define CONFIG_SPEED_RANGE_DEFAULT SPEED_RANGE_240

extern uint8_t config_speed_unit;
extern uint8_t config_altitude_unit;
extern uint8_t config_language;
extern uint8_t config_altitude_source;
extern uint8_t config_beep_enable;
extern uint8_t config_beep_volume;
extern uint8_t config_fps_display;
extern uint8_t config_attitude_fusion;
extern uint8_t config_speed_range;
extern uint32_t config_pressure_hpa;

attitude_angles_t config_save_get_attitude_zero(void);
bool config_save_has_attitude_zero(void);
bool config_save_set_attitude_zero(attitude_angles_t zero);
void config_save_init(void);
void config_save_print_all(void);
bool config_save_set(config_save_item_t item, uint8_t value);
uint8_t config_save_get(config_save_item_t item);
bool config_save_set_pressure(uint32_t pressure_hpa);
uint32_t config_save_get_pressure(void);

#ifdef __cplusplus
}
#endif

#endif
