#include "attitude-alarm.h"
#include "attitude-alarm-state.h"
#include "../configui/config-save.h"
#include "../refresh/refresh-data.h"
#include <math.h>

static attitude_alarm_state_t alarm_state;
static int last_page;

alert_t attitude_alarm_update(bool valid, float pitch, float roll, uint32_t now_ms)
{
    bool car=ges_show_type==8;
    bool enabled=config_save_get(car?CONFIG_SAVE_SLOPE_ENABLE:CONFIG_SAVE_ALARM_ENABLE);
    valid=valid && enabled && isfinite(pitch) && isfinite(roll);
    if(last_page!=ges_show_type) {
        last_page=ges_show_type;
        alarm_state=(attitude_alarm_state_t){0};
    }
    alert_t a={0};
    if(valid) a=angle_alert(car,pitch,roll,
        config_save_get(car?CONFIG_SAVE_SLOPE_PITCH:CONFIG_SAVE_PITCH_LIMIT),
        config_save_get(car?CONFIG_SAVE_SLOPE_ROLL:CONFIG_SAVE_ROLL_LIMIT));
    if(!attitude_alarm_state_update(&alarm_state,valid,a.id!=VOICE_NONE,now_ms))
        return (alert_t){0};
    return a;
}
