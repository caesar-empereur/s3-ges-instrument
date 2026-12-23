#ifndef CONFIGLVGL_H
#define CONFIGLVGL_H

#ifdef __cplusplus
extern "C" {
#endif

#include "lvgl.h"

void configlvgl_ui_init(void);
bool configlvgl_list_visible(void);
void configlvgl_limit_scroll_damage(lv_area_t *area);
const char *configlvgl_page_title(void);
void configlvgl_show_main(void);
void configlvgl_show_main_immediate(void);
void configlvgl_button_next(void);
void configlvgl_button_prev(void);
void configlvgl_button_confirm(void);
void configlvgl_button_confirm_long(void);
void configlvgl_button_return(void);

#ifdef __cplusplus
}
#endif

#endif
