#ifndef GESTURE_LVGL_H
#define GESTURE_LVGL_H

#include "gesdata.h"
#include "lvgl.h"
#include <stdbool.h>
#include <stdint.h>

#define GES_TYPE_INCLINOMETER 8

static inline bool ges_lvgl_is_attitude_type(int type)
{
    return type == 2 || type == 3 || type == GES_TYPE_INCLINOMETER;
}

#ifdef __cplusplus
extern "C" {
#endif

/**
 * 使用 LVGL 按原 drawGestureByData() 的逻辑绘制姿态页面。
 * bgType: 2=全屏天地背景，3=独立侧边刻度，8=车载坡度仪。
 */
bool drawGestureByDataLvgl(int16_t bgType, ges_data_t ges_data, int32_t x, int32_t y);
bool drawGestureByDataLvglEmbedded(int16_t bgType, ges_data_t ges_data,
                                  lv_obj_t * parent, int32_t x, int32_t y);
lv_obj_t * ges_lvgl_get_canvas(void);
uint8_t ges_layout_preview(void);
void ges_layout_set_preview(uint8_t type);
uint8_t ges_layout_type(void);

/*
 * 直接送屏模式：开启后姿态 canvas 隐藏，不再由 LVGL 贴图上屏；
 * 每画完一帧可通过 ges_lvgl_take_dirty_frame() 取走整块 canvas 自行提交。
 */
void ges_lvgl_set_direct_present(bool enable);
bool ges_has_two_buffers(void);
/* 直接送屏时画在 canvas 顶部的提示文字（帧率），内容变化会触发重画。 */
void ges_lvgl_set_overlay_text(const char * text);
/* 有新画好的一帧时返回 true 并给出缓冲信息，同时清除"有新帧"标记。 */
bool ges_lvgl_take_dirty_frame(const uint16_t ** buffer, uint32_t * width,
                               uint32_t * height, uint32_t * stride_bytes);

#ifdef __cplusplus
}
#endif

#endif
