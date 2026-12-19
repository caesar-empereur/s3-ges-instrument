#pragma once
#include <stdbool.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef enum {
    TRACK_STOPPED, TRACK_WAIT_GPS, TRACK_RECORDING, TRACK_SD_ERROR, TRACK_TASK_ERROR
} track_state_t;
typedef struct {
    track_state_t state;
    uint32_t points;
    uint32_t elapsed_s;
    char filename[80];
} track_status_t;
void track_recorder_init(void);
void track_recorder_set_manual(bool enabled);
bool track_recorder_manual_active(void);
track_status_t track_recorder_status(void);
uint32_t track_recorder_interval_seconds(uint8_t index);
#ifdef __cplusplus
}
#include "gpsdata.h"
void track_recorder_update(const gps_data_t & gps);
#endif
