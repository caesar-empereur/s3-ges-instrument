#include "attitude-alarm.h"
#include "../configui/global_config.h"
#include "attitude-alarm-state.h"
#include "../configui/config-save.h"
#include "../audio/beeper.h"
#include "../refresh/refresh-data.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include <math.h>

static portMUX_TYPE alarm_lock = portMUX_INITIALIZER_UNLOCKED;
static bool alarm_active;
#if APP_BEEPER_ENABLED
static TaskHandle_t alarm_task;
#endif
static attitude_alarm_state_t alarm_state;

bool attitude_alarm_exceeded(float pitch, float roll)
{
    return config_save_get(CONFIG_SAVE_ALARM_ENABLE) != 0 && isfinite(pitch) && isfinite(roll) &&
        (fabsf(pitch) > config_save_get(CONFIG_SAVE_PITCH_LIMIT) ||
         fabsf(roll) > config_save_get(CONFIG_SAVE_ROLL_LIMIT));
}

void attitude_alarm_update(bool valid, float pitch, float roll, uint32_t now_ms)
{
    valid = valid && config_save_get(CONFIG_SAVE_ALARM_ENABLE) != 0 && isfinite(pitch) && isfinite(roll);
    bool active = attitude_alarm_state_update(&alarm_state, valid,
                                              attitude_alarm_exceeded(pitch, roll), now_ms);
    portENTER_CRITICAL(&alarm_lock);
    alarm_active = active;
    portEXIT_CRITICAL(&alarm_lock);
}

bool attitude_alarm_is_active(void)
{
    portENTER_CRITICAL(&alarm_lock);
    bool active = alarm_active;
    portEXIT_CRITICAL(&alarm_lock);
    return active && ((ges_show_type >= 1 && ges_show_type <= 3) || ges_show_type == 8) &&
           config_save_get(CONFIG_SAVE_ALARM_ENABLE) != 0;
}

#if APP_BEEPER_ENABLED
static void alarm_worker(void * arg)
{
    (void)arg;
    for(;;) {
        bool active = attitude_alarm_is_active();
        if(active) {
            beeper_set_enabled(config_beep_enable != 0);
            beeper_set_volume(config_beep_volume);
            beeper_beep_while(2600, 100, attitude_alarm_is_active);
        }
        vTaskDelay(pdMS_TO_TICKS(active ? 180 : 50));
    }
}

#endif

void attitude_alarm_init(void)
{
#if APP_BEEPER_ENABLED
    /* Keep PWM control on the UI core; the higher-priority IMU sampler owns
     * core 0. Sound timing must not schedule work on the sampling core. */
    if(alarm_task == NULL && xTaskCreatePinnedToCore(alarm_worker, "att_alarm", 2048,
                                       NULL, 2, &alarm_task, portNUM_PROCESSORS > 1 ? 1 : 0) != pdPASS) {
        ESP_LOGE("att_alarm", "Cannot create beeper alarm task");
    }
#endif
}
