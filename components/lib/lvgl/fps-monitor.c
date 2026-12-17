#include "fps-monitor.h"

#include "../refresh/refresh-data.h"
#include "../configui/config-save.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "lvgl.h"
#include "freertos/FreeRTOS.h"
#include <stdio.h>

/*
 * 说明：
 * - fps 统计的是一个周期内实际提交到屏幕的帧数，画面不变化时 LVGL 不会刷新，
 *   帧率会很低（屏幕上的帧率文字每周期更新一次，本身也会产生约 1 帧/周期）。
 * - max_gap 是相邻两帧的最大间隔，比平均帧率更能反映"卡一下"的情况。
 * - present 是 display_idf_present_frame_buffer() 的耗时（旋转拷贝 + TE/VSYNC 等待）。
 * - 帧可能由送屏任务提交（LVGL 异步送屏），帧统计用 fps_mux 保护；
 *   loop 统计和 LVGL 定时器都在主循环任务里，不需要加锁。
 */

static const char * TAG = "fps";

static uint32_t window_frames;
static uint32_t window_max_gap_us;
static uint64_t window_present_total_us;
static uint32_t window_present_max_us;
static int64_t window_start_us;
static int64_t last_frame_us;
static portMUX_TYPE fps_mux = portMUX_INITIALIZER_UNLOCKED;
static char fps_text[40] = "-- FPS";
/* 屏幕上是否显示帧率，由菜单"帧率显示"配置项决定。 */
static bool fps_visible;

#if FPS_MONITOR_SHOW_ON_SCREEN
static lv_obj_t * fps_label;
#endif

const char * fps_monitor_get_text(void)
{
#if FPS_MONITOR_SHOW_ON_SCREEN
    /* 关闭时返回空字符串，姿态页直接送屏时就不会把帧率画进 canvas。 */
    return fps_visible ? fps_text : "";
#else
    return "";
#endif
}

void fps_monitor_set_visible(bool visible)
{
#if FPS_MONITOR_SHOW_ON_SCREEN
    ESP_LOGI(TAG,"overlay=%d",visible);
    fps_visible = visible;
    if(fps_label != NULL) {
        if(visible) {
            lv_label_set_text(fps_label, fps_text);
            lv_obj_remove_flag(fps_label, LV_OBJ_FLAG_HIDDEN);
        }
        else {
            lv_obj_add_flag(fps_label, LV_OBJ_FLAG_HIDDEN);
        }
    }
#else
    (void)visible;
#endif
}

bool fps_monitor_is_visible(void)
{
    return fps_visible;
}

typedef struct {
    uint64_t total_us;
    uint32_t max_us;
} stage_stat_t;

static uint32_t loop_count;
static stage_stat_t loop_sensor;
static stage_stat_t loop_ui;
static stage_stat_t loop_lvgl;
static stage_stat_t loop_period;
static int64_t last_loop_us;

static void stage_add(stage_stat_t * stat, uint32_t us)
{
    stat->total_us += us;
    if(us > stat->max_us) {
        stat->max_us = us;
    }
}

static uint32_t stage_avg(const stage_stat_t * stat, uint32_t count)
{
    return count ? (uint32_t)(stat->total_us / count) : 0;
}

void fps_monitor_record_loop(uint32_t sensor_us, uint32_t ui_us, uint32_t lvgl_us)
{
    int64_t now_us = esp_timer_get_time();
    if(last_loop_us != 0) {
        stage_add(&loop_period, (uint32_t)(now_us - last_loop_us));
    }
    last_loop_us = now_us;

    loop_count++;
    stage_add(&loop_sensor, sensor_us);
    stage_add(&loop_ui, ui_us);
    stage_add(&loop_lvgl, lvgl_us);
}

void fps_monitor_frame_presented(uint32_t present_us)
{
    int64_t now_us = esp_timer_get_time();
    portENTER_CRITICAL(&fps_mux);
    if(last_frame_us != 0) {
        uint32_t gap_us = (uint32_t)(now_us - last_frame_us);
        if(gap_us > window_max_gap_us) {
            window_max_gap_us = gap_us;
        }
    }
    last_frame_us = now_us;

    window_frames++;
    window_present_total_us += present_us;
    if(present_us > window_present_max_us) {
        window_present_max_us = present_us;
    }
    portEXIT_CRITICAL(&fps_mux);
}

static void fps_monitor_timer_cb(lv_timer_t * timer)
{
    (void)timer;
    int64_t now_us = esp_timer_get_time();
    int64_t elapsed_us = now_us - window_start_us;
    if(elapsed_us <= 0) {
        return;
    }

    /* 取出本周期的帧统计并清零（送屏任务可能同时在累加）。 */
    portENTER_CRITICAL(&fps_mux);
    const uint32_t frames = window_frames;
    const uint32_t max_gap_us = window_max_gap_us;
    const uint64_t present_total_us = window_present_total_us;
    const uint32_t present_max_us = window_present_max_us;
    window_frames = 0;
    window_max_gap_us = 0;
    window_present_total_us = 0;
    window_present_max_us = 0;
    portEXIT_CRITICAL(&fps_mux);

    uint32_t fps_x10 = (uint32_t)((uint64_t)frames * 10000000ULL / (uint64_t)elapsed_us);
    uint32_t present_avg_us = frames ? (uint32_t)(present_total_us / frames) : 0;
    uint32_t max_gap_ms = max_gap_us / 1000;

#if FPS_MONITOR_LOG_ENABLED
    ESP_LOGI(TAG, "page=%d fps=%lu.%lu frames=%lu max_gap=%lums present avg/max=%lu/%luus",
             ges_show_type,
             (unsigned long)(fps_x10 / 10), (unsigned long)(fps_x10 % 10),
             (unsigned long)frames,
             (unsigned long)max_gap_ms,
             (unsigned long)present_avg_us,
             (unsigned long)present_max_us);

    if(loop_count > 0) {
        /*
         * render 为每帧平均的 LVGL 耗时（总 lvgl 时间 / 提交帧数）。
         * 送屏现在由送屏任务并行完成，不在 lvgl 时间里，所以不再减去 present。
         */
        uint32_t render_avg_us = frames ? (uint32_t)(loop_lvgl.total_us / frames) : 0;
        ESP_LOGI(TAG, "loop n=%lu period avg/max=%lu/%luus sensor=%lu/%luus ui=%lu/%luus "
                 "lvgl=%lu/%luus render~%luus",
                 (unsigned long)loop_count,
                 (unsigned long)stage_avg(&loop_period, loop_count),
                 (unsigned long)loop_period.max_us,
                 (unsigned long)stage_avg(&loop_sensor, loop_count),
                 (unsigned long)loop_sensor.max_us,
                 (unsigned long)stage_avg(&loop_ui, loop_count),
                 (unsigned long)loop_ui.max_us,
                 (unsigned long)stage_avg(&loop_lvgl, loop_count),
                 (unsigned long)loop_lvgl.max_us,
                 (unsigned long)render_avg_us);
    }
#endif
    loop_count = 0;
    loop_sensor = (stage_stat_t){0};
    loop_ui = (stage_stat_t){0};
    loop_lvgl = (stage_stat_t){0};
    loop_period = (stage_stat_t){0};

#if FPS_MONITOR_SHOW_ON_SCREEN
    // Keep timing details in the serial log, off the instrument face.
    snprintf(fps_text, sizeof(fps_text), "%lu FPS", (unsigned long)((fps_x10+5)/10));
    if(fps_label != NULL && fps_visible) {
        lv_label_set_text(fps_label, fps_text);
    }
#endif

    window_start_us = now_us;
}

void fps_monitor_init(void)
{
#if FPS_MONITOR_SHOW_ON_SCREEN || FPS_MONITOR_LOG_ENABLED
    window_start_us = esp_timer_get_time();

#if FPS_MONITOR_SHOW_ON_SCREEN
    /* 放在 top layer 上，切换任何页面都显示在最上面，且不拦截触摸。 */
    fps_label = lv_label_create(lv_layer_sys());
    lv_label_set_text(fps_label, "-- FPS");
    lv_obj_set_style_text_font(fps_label, &lv_font_montserrat_18, 0);
    lv_obj_set_style_text_color(fps_label, lv_color_hex(0x00FF00), 0);
    lv_obj_set_style_bg_color(fps_label, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(fps_label, LV_OPA_TRANSP, 0);
    lv_obj_set_style_pad_hor(fps_label, 6, 0);
    lv_obj_set_style_pad_ver(fps_label, 2, 0);
    lv_obj_set_style_radius(fps_label, 4, 0);
    lv_obj_remove_flag(fps_label, LV_OBJ_FLAG_CLICKABLE);
    /* 圆屏四角看不到，放在顶部居中稍往下的位置。 */
    lv_obj_align(fps_label, LV_ALIGN_TOP_MID, 0, 48);
    /* config_save_init() 在显示初始化之前已经执行，这里可以直接读配置。 */
    fps_monitor_set_visible(config_save_get(CONFIG_SAVE_FPS_DISPLAY) == FPS_DISPLAY_ON);
#endif

    lv_timer_create(fps_monitor_timer_cb, FPS_MONITOR_PERIOD_MS, NULL);
    ESP_LOGI(TAG, "FPS monitor enabled, period=%dms, on_screen=%d",
             FPS_MONITOR_PERIOD_MS, FPS_MONITOR_SHOW_ON_SCREEN);
#endif
}
