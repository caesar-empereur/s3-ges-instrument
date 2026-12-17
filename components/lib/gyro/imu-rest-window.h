#ifndef IMU_REST_WINDOW_H
#define IMU_REST_WINDOW_H

#include <math.h>
#include <stdint.h>

/* The QMI board has a large fixed gyro bias. Use the startup-corrected
 * rates, and return only the residual bias for this window. Constant slow yaw
 * is not distinguishable from drift without an external reference. */
struct ImuRestWindow {
    uint32_t start_ms = 0, last_ms = 0, count = 0;
    float mean[6] = {}, m2[6] = {}, first_acc[3] = {};
    float bias_dps[3] = {};
    float gravity_g = 1.0f;
    bool stationary = false;
    // Fusion-only policy. The legacy caller keeps its original checks.
    bool reject_slow_tilt = false;
    float early_acc[3] = {}, late_acc[3] = {};
    uint32_t early_count = 0, late_count = 0;

    constexpr void reset() {
        count = 0;
        stationary = false;
    }

    constexpr bool update(uint32_t now, const float acc[3], const float gyro[3], bool allowed) {
        const float norm = sqrtf(acc[0]*acc[0] + acc[1]*acc[1] + acc[2]*acc[2]);
        if(!allowed || !isfinite(norm) || norm < 0.85f || norm > 1.20f) {
            reset();
            return false;
        }
        for(unsigned i = 0; i < 3; ++i) {
            if(!isfinite(gyro[i]) || fabsf(gyro[i]) > 20.0f) {
                reset();
                return false;
            }
        }
        if(count && now - last_ms > 50) reset();
        // Direction changes veto averaging real rotations into the bias.
        if(count || stationary) {
            for(unsigned i = 0; i < 3; ++i) {
                if(fabsf(acc[i] - first_acc[i]) > 0.06f) {
                    reset();
                    return false;
                }
            }
        }
        if(!count) {
            start_ms = now;
            early_count = late_count = 0;
            for(unsigned i = 0; i < 3; ++i) { early_acc[i] = 0; late_acc[i] = 0; }
            for(unsigned i = 0; i < 6; ++i) { mean[i] = 0; m2[i] = 0; }
            for(unsigned i = 0; i < 3; ++i) first_acc[i] = acc[i];
        }
        last_ms = now;
        ++count;
        if(reject_slow_tilt) {
            if(now - start_ms < 1000) {
                ++early_count;
                for(unsigned i = 0; i < 3; ++i) early_acc[i] += (acc[i] - early_acc[i]) / early_count;
            }
            if(now - start_ms >= 2000) {
                ++late_count;
                for(unsigned i = 0; i < 3; ++i) late_acc[i] += (acc[i] - late_acc[i]) / late_count;
            }
        }
        for(unsigned i = 0; i < 6; ++i) {
            const float value = i < 3 ? acc[i] : gyro[i-3];
            const float delta = value - mean[i];
            mean[i] += delta / count;
            m2[i] += delta * (value - mean[i]);
        }
        // Check continuously so a formerly valid rest state ends promptly.
        if(count >= 20) {
            for(unsigned i = 0; i < 3; ++i) {
                if(m2[i] / (count-1) > 0.015f*0.015f ||
                   m2[i+3] / (count-1) > 1.5f*1.5f || fabsf(mean[i+3]) > 3.0f) {
                    reset();
                    return false;
                }
            }
        }
        if(now - start_ms < 3000 || count < 100) return false;
        if(reject_slow_tilt) {
            // Constant slow pitch/roll has low gyro variance and used to be
            // averaged into bias. Compare time-separated gravity averages,
            // not individual noisy endpoints or a previously estimated bias.
            const float early_norm = sqrtf(early_acc[0]*early_acc[0] + early_acc[1]*early_acc[1] + early_acc[2]*early_acc[2]);
            const float late_norm = sqrtf(late_acc[0]*late_acc[0] + late_acc[1]*late_acc[1] + late_acc[2]*late_acc[2]);
            if(early_count < 20 || late_count < 20 || early_norm < 0.1f || late_norm < 0.1f) { reset(); return false; }
            float direction_error2 = 0.0f;
            for(unsigned i = 0; i < 3; ++i) {
                const float delta = early_acc[i] / early_norm - late_acc[i] / late_norm;
                direction_error2 += delta * delta;
            }
            // 0.3 degree change between first- and last-second means.
            if(direction_error2 > 0.005235982f * 0.005235982f) { reset(); return false; }
        }
        for(unsigned i = 0; i < 3; ++i) bias_dps[i] = mean[i+3];
        gravity_g = sqrtf(mean[0]*mean[0] + mean[1]*mean[1] + mean[2]*mean[2]);
        stationary = true;
        // Start a new averaging window but keep rest until a check rejects it.
        count = 0;
        return true;
    }
};

#endif
