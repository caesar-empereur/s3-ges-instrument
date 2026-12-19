#pragma once
#include "battery.h"

typedef struct {
    uint8_t low_seconds;
    uint8_t critical_samples;
} battery_policy_t;

static inline bool battery_critical(const battery_status_t *s)
{
    // Reject contradictory readings (e.g. uninitialized SOC on a full cell).
    return s->state == BATTERY_STATE_PRESENT_ESTIMATED && s->percent < 2 &&
           s->external_power_known && !s->external_power_present && s->discharging &&
           s->voltage_mv >= 2000 && s->voltage_mv <= 3800;
}

// One sample per second. Missing data breaks the shutdown sequence.
static inline void battery_policy_step(battery_policy_t *p, battery_status_t *s)
{
    const bool low = s->state == BATTERY_STATE_PRESENT_ESTIMATED && s->percent < 10;
    s->low_warning = low && p->low_seconds < 3;
    p->low_seconds = low ? (p->low_seconds + 1) % 60 : 0;
    if(!battery_critical(s)) p->critical_samples = 0;
    else if(p->critical_samples < 6) ++p->critical_samples;
    s->shutdown_warning = p->critical_samples >= 2;
}
