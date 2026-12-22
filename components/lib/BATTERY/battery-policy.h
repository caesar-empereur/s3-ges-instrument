#pragma once
#include "battery.h"

enum { BATTERY_PLUG_MS = 2000 };

typedef struct {
    bool plugged;
    bool showing;
    uint32_t start_ms;
} battery_plug_t;

// A failed I2C read is not an unplug. A powered boot counts as one insert.
static inline bool battery_plug_step(battery_plug_t *p, const battery_status_t *s,
                                     uint32_t now, bool shutdown)
{
    if(s->external_power_known) {
        if(!p->plugged && s->external_power_present) {
            p->showing = true;
            p->start_ms = now;
        }
        p->plugged = s->external_power_present;
    }
    if(shutdown || !p->plugged || now - p->start_ms >= BATTERY_PLUG_MS) p->showing = false;
    return p->showing;
}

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
