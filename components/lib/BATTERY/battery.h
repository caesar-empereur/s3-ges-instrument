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
    /* AXP2101 battery terminal voltage. The gauge reports SOC separately. */
    uint16_t voltage_mv;
    /* Latest unfiltered battery-node voltage, matching the former BAT NOW. */
    uint16_t sample_voltage_mv;
    uint8_t percent;
    bool low_warning;
    bool shutdown_warning;
    bool discharging;
    bool charging;
    /* VBUS presence is not proof of charging. */
    bool external_power_known;
    bool external_power_present;
    uint32_t revision;
} battery_status_t;

/* All calls belong to the Arduino/UI loop task. No ADC work during drawing. */
bool battery_init(void);
void battery_poll(void);
bool battery_shutdown_due(void);
uint32_t battery_power_key_duration_ms(void);
void battery_shutdown_if_critical(void);
battery_status_t battery_get_status(void);

#ifdef __cplusplus
}
#endif
#endif
