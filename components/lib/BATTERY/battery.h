#ifndef BATTERY_H
#define BATTERY_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    BATTERY_STATE_UNKNOWN = 0,
    BATTERY_STATE_ABSENT,
    BATTERY_STATE_PRESENT_ESTIMATED,
} battery_state_t;

typedef struct {
    battery_state_t state;
    /* Filtered battery-node voltage used by the percentage calculation. */
    uint16_t voltage_mv;
    /* Latest unfiltered battery-node voltage, matching the former BAT NOW. */
    uint16_t sample_voltage_mv;
    uint8_t percent;
    bool shutdown_warning;
    /* External power is not proof of charging. Unknown on the stock PCB. */
    bool external_power_known;
    bool external_power_present;
    uint32_t revision;
} battery_status_t;

/* All calls belong to the Arduino/UI loop task. No ADC work during drawing. */
bool battery_init(void);
void battery_poll(void);
battery_status_t battery_get_status(void);

#ifdef __cplusplus
}
#endif
#endif
