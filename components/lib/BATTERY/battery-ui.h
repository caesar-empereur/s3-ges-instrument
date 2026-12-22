#ifndef BATTERY_UI_H
#define BATTERY_UI_H
#include "battery.h"
#include <lvgl.h>
#ifdef __cplusplus
extern "C" {
#endif
/* Draw into the attitude canvas, including the direct-present path. */
void battery_ui_draw(lv_layer_t * layer, const battery_status_t * status, int32_t x, int32_t y);
void battery_ui_init(void);
void battery_ui_power_frame(bool show, uint16_t degrees);
void battery_ui_plug_tick(bool show, uint32_t elapsed_ms);
void battery_ui_set_direct_present(bool active);
uint32_t battery_ui_animation_frame(void);
int32_t battery_ui_get_x(int32_t width, int32_t height);
#ifdef __cplusplus
}
#endif
#endif
