#ifndef FPS_MONITOR_H
#define FPS_MONITOR_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * 刷新帧率监视器：统计真正提交到屏幕的帧（flush 最后一块后调用 present 的次数）。
 * 每个统计周期在屏幕顶部显示一次，并在 idf monitor 输出一行日志。
 * 不需要时把对应宏改成 0 即可。
 */
#ifndef FPS_MONITOR_SHOW_ON_SCREEN
#define FPS_MONITOR_SHOW_ON_SCREEN 1   /* 1 = 屏幕顶部显示帧率 */
#endif

#ifndef FPS_MONITOR_LOG_ENABLED
#define FPS_MONITOR_LOG_ENABLED 1      /* 1 = idf monitor 输出帧率日志 */
#endif

#ifndef FPS_MONITOR_PERIOD_MS
#define FPS_MONITOR_PERIOD_MS 1000     /* 统计/刷新显示的周期 */
#endif

/* 在 lv_display_create() 之后调用一次；屏幕是否显示按"帧率显示"配置项初始化。 */
void fps_monitor_init(void);

/*
 * 运行时开关屏幕上的帧率显示（菜单"帧率显示"切换时调用，立即生效）。
 * 只影响屏幕显示；idf monitor 日志仍由 FPS_MONITOR_LOG_ENABLED 控制。
 */
void fps_monitor_set_visible(bool visible);
bool fps_monitor_is_visible(void);

/* 每提交一帧调用一次，present_us 为本次提交到屏幕（拷贝/旋转 + 等待同步）的耗时。 */
void fps_monitor_frame_presented(uint32_t present_us);

/*
 * GFX 页面主循环每圈调用一次，记录各阶段耗时（微秒）：
 * sensor_us = 读传感器，ui_us = 画 canvas（含取 GPS 数据），
 * lvgl_us = lv_timer_handler()（含 LVGL 渲染 + 提交到屏幕）。
 * 结果和帧率一起每周期输出一行 "loop ..." 日志。
 */
void fps_monitor_record_loop(uint32_t sensor_us, uint32_t ui_us, uint32_t lvgl_us);

/*
 * 当前要显示的帧率文字（如 "58.9 FPS  max 21ms"），每周期更新一次。
 * 姿态页直接送屏时 LVGL 的 top layer 不会上屏，由页面自己把这段文字画进 canvas。
 * 关闭屏幕显示时返回空字符串。
 */
const char * fps_monitor_get_text(void);

#ifdef __cplusplus
}
#endif

#endif
