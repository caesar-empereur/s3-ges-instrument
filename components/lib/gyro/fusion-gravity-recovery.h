#ifndef FUSION_GRAVITY_RECOVERY_H
#define FUSION_GRAVITY_RECOVERY_H

#include <math.h>
#include <stdint.h>

/* Short gravity-trust window for the FUSION path only. It never estimates
 * gyro bias or changes the three-second calibration window. With no GPS, constant acceleration is not observable
 * from acceleration magnitude/variance alone. For rest candidates use a broad
 * physical norm range plus local vector/variance checks: a reference learned
 * in another orientation is not a six-face accelerometer calibration. Cruise
 * keeps the strict reference-relative gate. */
struct FusionGravityRecovery {
    uint32_t start_ms = 0, last_ms = 0, count = 0;
    float mean[6] = {}, m2[6] = {}, first_acc[3] = {};
    bool settled = false;

    constexpr void reset() { count = 0; settled = false; }

    constexpr bool update(uint32_t now, const float acc[3], const float gyro[3],
                float gravity_g, bool allowed, bool rest_candidate = false) {
        const float norm = sqrtf(acc[0]*acc[0] + acc[1]*acc[1] + acc[2]*acc[2]);
        if(!allowed || !isfinite(norm) || !isfinite(gravity_g) || gravity_g < 0.1f ||
           (rest_candidate ? norm < 0.85f || norm > 1.20f :
                             fabsf(norm - gravity_g) > gravity_g * 0.03f)) {
            reset();
            return false;
        }
        for(unsigned i = 0; i < 3; ++i) {
            if(!isfinite(gyro[i]) || fabsf(gyro[i]) > 10.0f) {
                reset();
                return false;
            }
        }
        if((count || settled) && now - last_ms > 50) reset();
        if(count || settled) {
            for(unsigned i = 0; i < 3; ++i) {
                if(fabsf(acc[i] - first_acc[i]) > 0.035f) {
                    reset();
                    return false;
                }
            }
        }
        if(!count) {
            start_ms = now;
            for(unsigned i = 0; i < 6; ++i) { mean[i] = 0; m2[i] = 0; }
            for(unsigned i = 0; i < 3; ++i) first_acc[i] = acc[i];
        }
        last_ms = now;
        ++count;
        for(unsigned i = 0; i < 6; ++i) {
            const float value = i < 3 ? acc[i] : gyro[i-3];
            const float delta = value - mean[i];
            mean[i] += delta / count;
            m2[i] += delta * (value - mean[i]);
        }
        if(count >= 10) {
            const float spin_mean = sqrtf(mean[3]*mean[3] + mean[4]*mean[4] + mean[5]*mean[5]);
            if(spin_mean > (rest_candidate ? 3.0f : 1.5f)) { reset(); return false; }
            for(unsigned i = 0; i < 3; ++i) {
                if(m2[i] / (count-1) > 0.008f*0.008f || m2[i+3] / (count-1) > 2.0f*2.0f) {
                    reset();
                    return false;
                }
            }
        }
        if(now - start_ms >= 350 && count >= 10) {
            settled = true;
            count = 0;
        }
        return settled;
    }
};

#endif
