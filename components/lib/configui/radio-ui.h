#pragma once
#include "lvgl.h"
lv_obj_t *radio_ui_create(bool ble);
bool radio_ui_back(void);
void configlvgl_radio_content_ready(lv_obj_t *screen);
