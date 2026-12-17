#ifndef HORIZON_DRAW_LVGL_H
#define HORIZON_DRAW_LVGL_H

#include "lvgl.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Two bit planes per 12-line band. A bit covers 16 pixels horizontally.
// Both clear means the tile contains graphics or the horizon boundary.
typedef struct {
    uint32_t sky[40], ground[40], redraw[40], groups;
} horizon_tiles_t;
const horizon_tiles_t *gesture_tiles_for(const uint16_t *frame);
void horizon_begin(horizon_tiles_t *tiles, uint32_t groups);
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
