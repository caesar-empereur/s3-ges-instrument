#ifndef FLIGHT_RECORDER_CONTROL_H
#define FLIGHT_RECORDER_CONTROL_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool requested, stopping, running, task_error;
    uint32_t elapsed_s, sample_age_ms, written, dropped, write_errors;
    char filename[96];
} FlightRecorderStatus;

/* UI requests only: all SD operations run in the recorder task.
 * Stop drains accepted samples, syncs and closes before allowing a new start. */
bool flight_recorder_start(void);
void flight_recorder_stop(void);
FlightRecorderStatus flight_recorder_status(void);

#ifdef __cplusplus
}
#endif
#endif
