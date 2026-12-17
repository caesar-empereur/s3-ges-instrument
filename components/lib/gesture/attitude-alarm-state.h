#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    bool active;
    bool pending;
    bool pending_value;
    uint32_t pending_since_ms;
} attitude_alarm_state_t;

/* Debounce the warning only. Never filter, freeze or rewrite sensor angles.
 * A short excursion must persist for 100 ms to enter; a 500 ms normal period
 * clears it, so boundary noise cannot toggle the overlay at the beep cadence. */
static inline bool attitude_alarm_state_update(attitude_alarm_state_t * state,
                                               bool valid, bool exceeded, uint32_t now_ms)
{
    if(!valid) {
        state->active = false;
        state->pending = false;
    }
    else if(exceeded == state->active) {
        state->pending = false;
    }
    else if(!state->pending || state->pending_value != exceeded) {
        state->pending = true;
        state->pending_value = exceeded;
        state->pending_since_ms = now_ms;
    }
    else if((uint32_t)(now_ms - state->pending_since_ms) >= (exceeded ? 100U : 500U)) {
        state->active = exceeded;
        state->pending = false;
    }
    return state->active;
}
