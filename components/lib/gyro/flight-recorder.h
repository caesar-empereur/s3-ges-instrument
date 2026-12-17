#ifndef FLIGHT_RECORDER_H
#define FLIGHT_RECORDER_H

#include "flight-recorder-control.h"

/* Manual diagnostic CSV recording, independent of GPX and current screen.
 * A bounded queue isolates the 200Hz IMU task from all filesystem operations. */
#ifndef FLIGHT_RECORDER_ENABLED
#define FLIGHT_RECORDER_ENABLED 1
#endif

struct FlightSample {
    uint64_t time_us;
    float dt_s;
    float acc_g[3], gyro_dps[3];
    int16_t raw[7]; // accel XYZ, temperature, gyro XYZ from one checked frame
    float roll_deg, pitch_deg, kp, temperature_c;
    float yaw;
    uint32_t read_errors;
    bool fusion, acc_used, timing_gap;
    uint8_t reset_state;
};

void flight_recorder_init();
void flight_recorder_submit(const FlightSample & sample);

#endif
