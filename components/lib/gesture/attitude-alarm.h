#pragma once
#include <stdbool.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#include "../audio/alert-policy.h"
alert_t attitude_alarm_update(bool valid, float pitch, float roll, uint32_t now_ms);
#ifdef __cplusplus
}
#endif
