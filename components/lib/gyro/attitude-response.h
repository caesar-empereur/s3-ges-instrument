#pragma once
#include "fusion.h"

namespace imu {
// P4 smooth_angle: shortest angular path and time-corrected gains at 30 Hz.
constexpr inline float smooth_angle(float target,float old,float dt,bool forward_accel=false){
    auto wrap=[](float d){return d>180?d-360:d< -180?d+360:d;};
    float delta=wrap(target-old), distance=fabsf(delta);
    float alpha=distance>25.f?.5f:.25f;
    // Extra responsiveness only during a distinct fore/aft transient.
    // Do not scale the angle itself or amplify stationary accelerometer noise.
    if(forward_accel && distance>2.f)
        alpha=fmaxf(alpha,.25f+.12f*fminf(1.f,(distance-2.f)/5.f));
    if(distance<.6f) alpha*=distance/.6f;
    float gain=1-powf(1-alpha,30*fminf(.2f,fmaxf(.001f,dt)));
    return wrap(old+delta*gain);
}
struct AngleResponse {
    Vec value{};
    unsigned rotation=4;
    constexpr Vec sample(Vec raw,float dt,unsigned turns,Vec rate){
        if(rotation!=turns || dt>.25f){
            rotation=turns;
            return value=raw;
        }
        value.x=smooth_angle(raw.x,value.x,dt);
        value.y=smooth_angle(raw.y,value.y,dt,rate.norm()<12.f);
        value.z=raw.z;
        return value;
    }
};
}
