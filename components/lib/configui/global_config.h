#ifndef GLOBAL_CONFIG_H
#define GLOBAL_CONFIG_H

// Temporary touch isolation: disable sensors and GPS UART; set to 0 to restore.
#define APP_TOUCH_ISOLATION_ENABLED 0

// Beeper activity can be enabled independently of the selected screen.
#define APP_BEEPER_ENABLED 1

#define SCREEN_TYPE_WAVESHARE_S3 7
#define ACTIVE_SCREEN_TYPE SCREEN_TYPE_WAVESHARE_S3
#define APP_BATTERY_ENABLED 1
#define SCREEN_W 480
#define SCREEN_H 480
#define UI_W SCREEN_W
#define UI_H SCREEN_H
#define REFRESH_LAYOUT_STRIP 0
#define REFRESH_LAYOUT_RECTANGLE 0

// Disable LVGL only when the boot button is used for page switching.
#define USE_LVGL 1

// 运行时调试日志总开关：0=关闭周期性调试输出，1=开启。
// 关闭后仍会保留初始化、警告和错误日志。
#ifndef APP_RUNTIME_DEBUG_LOG_ENABLED
#define APP_RUNTIME_DEBUG_LOG_ENABLED 0
#endif

#endif
