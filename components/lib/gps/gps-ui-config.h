#ifndef GPS_UI_CONFIG_H
#define GPS_UI_CONFIG_H

#include "../configui/global_config.h"
#include <stdint.h>

#if REFRESH_LAYOUT_STRIP
#define GPS_SP_W_LV UI_W_EDGE
#define GPS_SP_H_LV UI_H_EDGE
#else
#define GPS_SP_W_LV UI_W
#define GPS_SP_H_LV UI_H
#endif

/* The original GPS page was designed on a 480 x 480 canvas. Keep all layout
 * coordinates proportional when the GPS canvas has a different aspect ratio. */
#define GPS_UI_REFERENCE_W 480
#define GPS_UI_REFERENCE_H 480
#define GPS_UI_X(value) \
    ((int32_t)(((int64_t)GPS_SP_W_LV * (value) + GPS_UI_REFERENCE_W / 2) / GPS_UI_REFERENCE_W))
#define GPS_UI_Y(value) \
    ((int32_t)(((int64_t)GPS_SP_H_LV * (value) + GPS_UI_REFERENCE_H / 2) / GPS_UI_REFERENCE_H))

#define GPS_COLOR_LV 0x00FF00
#define GPS_WARNING_COLOR_LV 0xFFFF00
#define GPS_BG_COLOR_LV 0x000000

#define GPS_FONT_LV app_font_22

#endif
