#ifndef COMPASS_LVGL_H
#define COMPASS_LVGL_H

#include "lvgl.h"
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Redraw the complete compass into its off-screen LVGL canvas and display the
 * canvas at the requested screen coordinate.
 */
bool compass_lvgl_draw_at(int16_t yaw, int32_t x, int32_t y);
bool compass_lvgl_draw_embedded_at(int16_t yaw, lv_obj_t * parent,
                                  int32_t x, int32_t y);

/** Redraw the compass at its current position. */
bool compass_lvgl_draw(int16_t yaw);
void compass_lvgl_set_heading_status(bool gps_source, bool fix_valid, bool heading_valid);

lv_obj_t * compass_lvgl_get_canvas(void);
void compass_lvgl_release_canvas(void);
lv_obj_t * compass_lvgl_get_screen(void);

#ifdef __cplusplus
}
#endif

#endif
