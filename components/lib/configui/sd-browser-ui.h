#pragma once
#include "lvgl.h"
#include <stdbool.h>
void sd_browser_ui_init(lv_obj_t * screen, lv_obj_t * content);
void sd_browser_ui_move(int direction);
void sd_browser_ui_confirm(void);
bool sd_browser_ui_back(void);
