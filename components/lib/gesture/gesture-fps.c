#include "gesture-fps.h"

#include "../configui/global_config.h"
#include "esp_log.h"
#include "esp_timer.h"
#include <stdint.h>

#define GESTURE_FPS_LOG_PERIOD_US 1000000

#if APP_RUNTIME_DEBUG_LOG_ENABLED
static const char * TAG = "gesture_fps";
#endif
static bool gesture_active;
static uint32_t frame_count;
static int64_t period_start_us;

void gesture_fps_set_active(bool active)
{
    if(gesture_active == active) {
        return;
    }

    gesture_active = active;
    frame_count = 0;
    period_start_us = active ? esp_timer_get_time() : 0;
}

void gesture_fps_frame_presented(void)
{
    if(!gesture_active) {
        return;
    }

    int64_t now_us = esp_timer_get_time();
    if(period_start_us == 0) {
        period_start_us = now_us;
    }

    frame_count++;
    int64_t elapsed_us = now_us - period_start_us;
    if(elapsed_us < GESTURE_FPS_LOG_PERIOD_US) {
        return;
    }

#if APP_RUNTIME_DEBUG_LOG_ENABLED
    float fps = frame_count * 1000000.0f / elapsed_us;
    ESP_LOGI(TAG, "Attitude UI FPS: %.1f (%lu frames / %lld ms)",
             fps, (unsigned long)frame_count, (long long)(elapsed_us / 1000));
#endif

    frame_count = 0;
    period_start_us = now_us;
}
