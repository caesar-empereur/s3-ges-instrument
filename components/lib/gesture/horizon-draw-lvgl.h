#ifndef HORIZON_DRAW_LVGL_H
#define HORIZON_DRAW_LVGL_H

#include "lvgl.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define HORIZON_LVGL_SKY_COLOR 0x008080
#define HORIZON_LVGL_GROUND_COLOR 0x964B00

/**
 * 在 LVGL RGB565 canvas 的帧缓冲区中绘制圆形天地背景。
 *
 * pitch 控制地平线上下移动，roll 控制地平线旋转；radius、center_x、
 * center_y 分别控制背景圆半径和圆心。函数直接写像素缓冲区，不为每条
 * 扫描线创建 LVGL draw task，适合传感器姿态的高频动态刷新。
 */
void drawSkyGroudAngleByCircleLvgl(lv_layer_t * bgSprP, float pitch,
                                   float roll, int32_t radius,
                                   float center_x, float center_y);

#ifdef __cplusplus
}
#endif

#endif
