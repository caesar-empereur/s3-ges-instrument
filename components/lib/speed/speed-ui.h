#pragma once
#include "lvgl.h"
#include "theme.h"
bool speed_theme_action(int page,dashboard::Choice op);
bool speed_theme_touch(int page,int x,int y,int dx,int dy);
void speed_ui_draw_at(int page,float speed,int32_t x,int32_t y);
lv_obj_t *speed_ui_get_canvas();
void speed_ui_release_canvas();
