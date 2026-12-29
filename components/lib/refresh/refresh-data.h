
#ifndef REFRESH_DATA_H
#define REFRESH_DATA_H

#include "../configui/global_config.h"

// #include "gesture-rgb.h"
// #include "receive-mpu.h"
// #include "receive-mavlink.h"

#ifdef __cplusplus
extern "C" {
#endif


// -------------------- By MiluoOffical 2026.02.02 --------------
void show_gesture();  //显示红屏, 并标记红屏状态为true, - 函数定义
// void lvgl_custom_handler();    //进入lvgl控制, 此函数检测红屏标记值, 如果不处于红屏状态, 调用 lv_timer_handler();
void return_to_lvgl(); //退出红屏状态, 并切换到menu屏幕
void update_gfx_screen();
bool instrument_drawer_open(void);
bool instrument_drawer_swipe(int y,int dx,int dy);
void instrument_drawer_close(void);
void ges_show_handler();       //进入lvgl控制, 此函数检测红屏标记值, 如果不处于红屏状态, 调用 lv_timer_handler();
extern int ges_show_type;
bool gfx_page_available(int index);
void gfx_reserve_enabled_canvases(void);
void gfx_release_disabled_canvases(void);
int gfx_next_screen_type(int current);
int gfx_prev_screen_type(int current);
int gfx_normalize_screen_type(int current);
float get_obd_adapter_voltage(void);


#ifdef __cplusplus
} /*extern "C"*/
#endif

#define GFX_SCREENS    15  // Maximum page ID; carousel order is defined by gfx_pages.
// Actual pages (including the rectangle map exclusion) are selected by gfx_pages.
#define GFX_SWITCH_SCREENS GFX_SCREENS
#define USE_LOOP_SLIDE 1   //是否允许连续滑屏 (屏幕3→屏幕1) 这样

#ifndef REFRESH_LAYOUT_STRIP
#define REFRESH_LAYOUT_STRIP 0
#endif

#ifndef REFRESH_LAYOUT_RECTANGLE
#define REFRESH_LAYOUT_RECTANGLE 0
#endif

#if REFRESH_LAYOUT_STRIP
#define STRIP_LEFT_UI_X 0
#define STRIP_LEFT_UI_Y ((SCREEN_H - UI_H_EDGE) / 2)
#define STRIP_CENTER_UI_X UI_W_EDGE
#define STRIP_CENTER_UI_Y ((SCREEN_H - UI_H_MID) / 2)
#define STRIP_RIGHT_UI_X (UI_W_EDGE + UI_W_MID)
#define STRIP_RIGHT_UI_Y ((SCREEN_H - UI_H_EDGE) / 2)
#else
#define STRIP_LEFT_UI_X 0
#define STRIP_LEFT_UI_Y 20
#define STRIP_CENTER_UI_X 420
#define STRIP_CENTER_UI_Y 0
#define STRIP_RIGHT_UI_X 860
#define STRIP_RIGHT_UI_Y 20
#endif

#define RECT_LEFT_UI_X 0
#define RECT_LEFT_UI_Y 0
#define RECT_RIGHT_UI_X 400
#define RECT_RIGHT_UI_Y 0

#endif
