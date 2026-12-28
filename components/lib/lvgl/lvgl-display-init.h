#ifndef LVGL_DISPLAY_INIT_H
#define LVGL_DISPLAY_INIT_H

#include <stdbool.h>
#include <stdint.h>
#include "../configui/global_config.h"

#define ATTITUDE_DIRECT_PRESENT_ENABLED 1
#define LVGL_ASYNC_PRESENT_ENABLED 0
bool lvgl_touch_init(bool skip);
void lvgl_display_init(void);
void lvgl_check_touch(void);
#ifdef __cplusplus
#include "page-slide.h"
void page_slide_begin(PageSlide direction);
void page_slide_commit();
bool page_slide_tick();
void display_power_animation(bool show, uint16_t degrees);
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* Call before changing menu rows or loading the destination screen. */
void lvgl_menu_slide_begin(bool back);
bool lvgl_set_screen_rotation(uint8_t turns);
void lvgl_ignore_gfx_gesture_until_release(void);
void lvgl_clear_and_refresh_screen(void);
void lvgl_get_and_reset_flush_stats(uint32_t * count, uint64_t * pixels,
                                    uint64_t * total_us, uint32_t * max_us);

/*
 * active = true 时由页面自己送屏，LVGL 仍然正常渲染（触摸、动画、定时器照常），
 * 但 flush 时不再提交到屏幕；切回 false 时整屏重画一次，让 LVGL 接管显示。
 */
void lvgl_set_external_present(bool active);

/* 提交一块外部整屏 RGB565 缓冲；尺寸/行宽不符或驱动不支持时返回 false。 */
bool lvgl_present_external_frame(const uint16_t * frame_buffer, uint32_t width,
                                 uint32_t height, uint32_t stride_bytes);

#ifdef __cplusplus
}
#endif

#endif
