#pragma once
#include <stdbool.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
bool attitude_alarm_exceeded(float pitch, float roll);
void attitude_alarm_init(void);
void attitude_alarm_update(bool valid, float pitch, float roll, uint32_t now_ms);
bool attitude_alarm_is_active(void);
#ifdef __cplusplus
}
#endif
