#ifndef GPS_UI_LVGL_H
#define GPS_UI_LVGL_H

#include "gpsdata.h"
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Draw the complete GPS UI with its top-left corner at (x, y). */
void gps_ui_draw_at(gps_data_t gps_data, int32_t x, int32_t y);
void elevation_sample(const gps_data_t *gps, uint32_t now_ms);
void elevation_draw_at(const gps_data_t *gps, int32_t x, int32_t y);
void gps_ui_draw_embedded_at(gps_data_t gps_data, lv_obj_t * parent, int32_t x, int32_t y);
lv_obj_t * gps_ui_lvgl_get_screen(void);
lv_obj_t * gps_ui_lvgl_get_canvas(void);

#ifdef __cplusplus
}
#endif

#endif
