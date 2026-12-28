#ifndef HORIZON_DRAW_LVGL_H
#define HORIZON_DRAW_LVGL_H

#include "lvgl.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// A bit covers 16x12 pixels. All planes clear means dynamic content.
#define HORIZON_WINDOW (1u<<31)
#define HORIZON_ALL 0x3fffffffu
// GS3: include the antialiased ends of the marks beyond the 80px tapes.
#define HORIZON_SIDES (0x3fu | (0x3fu<<24))
#define HORIZON_SIDE_FIRST 9
#define HORIZON_SIDE_END 31
#define HORIZON_DIAL_FIRST 32
typedef struct {
    uint32_t sky[40], ground[40], fixed[40], redraw[40], groups;
    int32_t speed, altitude, yaw;
    uint8_t valid;
} horizon_tiles_t;
static inline uint32_t horizon_same(const horizon_tiles_t *a,const horizon_tiles_t *b,int r)
{
    if(!a->groups || a->groups!=b->groups) return 0;
    uint32_t same=(a->sky[r]&b->sky[r])|(a->ground[r]&b->ground[r]);
    if(!(a->groups&HORIZON_WINDOW)) return same;
    uint32_t fixed=a->fixed[r]&b->fixed[r];
    if(r>=HORIZON_DIAL_FIRST && a->yaw!=b->yaw) fixed=0;
    if(r>=HORIZON_SIDE_FIRST && r<HORIZON_SIDE_END &&
       (a->speed!=b->speed || a->altitude!=b->altitude || a->valid!=b->valid))
        fixed&=~HORIZON_SIDES;
    return same|fixed;
}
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
