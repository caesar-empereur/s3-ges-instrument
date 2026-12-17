#ifndef ATTITUDE_ZERO_H
#define ATTITUDE_ZERO_H
#include <stdbool.h>
#include <math.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef struct { float roll, pitch, yaw; } attitude_angles_t;
/* Called on the UI loop, after the sensor update. */
bool attitude_get_angles(attitude_angles_t *angles);
bool attitude_zero_current(void);

static inline float attitude_normalize_180(float angle)
{
    while(angle > 180.0f) angle -= 360.0f;
    while(angle < -180.0f) angle += 360.0f;
    return angle;
}

/* Preserve the sensor driver's established roll/pitch semantics.  In
 * particular, roll must still reach +/-180 degrees when the sensor is
 * inverted.  Treat zeroing as an angular datum change instead of rebuilding
 * Euler angles from a mounting matrix; the latter changes the rotation axis
 * after a non-zero pitch calibration and breaks the existing inverted-flight
 * display behaviour. */
static inline attitude_angles_t attitude_apply_zero(attitude_angles_t value,
                                                     attitude_angles_t zero)
{
    attitude_angles_t result = {
        attitude_normalize_180(value.roll - zero.roll),
        attitude_normalize_180(value.pitch - zero.pitch),
        attitude_normalize_180(value.yaw - zero.yaw)
    };
    return result;
}
#ifdef __cplusplus
}
#endif
#endif
