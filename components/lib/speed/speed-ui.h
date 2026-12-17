#ifndef SPEED_UI_H
#define SPEED_UI_H

#include <stdint.h>
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

void speed_ui_draw(float speed);
/* Draw the complete speed UI canvas with its top-left corner at (x, y). */
void speed_ui_draw_at(float speed, int32_t x, int32_t y);
void speed_ui_draw_embedded_at(float speed, lv_obj_t * parent, int32_t x, int32_t y);
void speed_ui_set_position(int32_t x, int32_t y);
/* Use this screen as the parent for other LVGL panels in a composite layout. */
lv_obj_t * speed_ui_get_screen(void);
lv_obj_t * speed_ui_get_canvas(void);

#ifdef __cplusplus
}
#endif

#endif
