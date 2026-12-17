#pragma once
#include "fusion.h"
#include "fusion-gravity-recovery.h"
#include "imu-rest-window.h"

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

struct GravityFusion {
    Filter attitude;
    FusionGravityRecovery window;
    ImuRestWindow long_rest;
    Vec lpf1{},lpf2{};
    float gravity=1.f,kp=0;
    bool recovered=false;
    constexpr void align(Vec a){
        // The P4 obtains heading from its magnetometer. Preserve relative
        // heading on this six-axis board when re-levelling roll and pitch.
        float half=.5f*atan2f(2*(attitude.w*attitude.z+attitude.x*attitude.y),
                             1-2*(attitude.y*attitude.y+attitude.z*attitude.z));
        attitude.align(a);
        Filter q=attitude;
        float c=cosf(half),s=sinf(half);
        attitude={c*q.w-s*q.z,c*q.x-s*q.y,c*q.y+s*q.x,c*q.z+s*q.w};
        gravity=a.norm();
        lpf1=lpf2=a;
    }
    // Inputs already include the QMI startup bias correction. The long
    // window therefore learns a residual, not a new absolute offset.
    constexpr bool step(Vec a,Vec rate,float dt,uint32_t now,bool clipped,Vec &residual){
        bool valid=dt>0 && dt<.05f && !clipped;
        float acc[]={a.x,a.y,a.z},gyro[]={rate.x,rate.y,rate.z};
        long_rest.reject_slow_tilt=true;
        bool calibrated=long_rest.update(now,acc,gyro,valid);
        recovered=window.update(now,acc,gyro,gravity,valid,true);
        kp=0;
        if(!valid) return false;
        if(calibrated){
            residual={long_rest.bias_dps[0],long_rest.bias_dps[1],long_rest.bias_dps[2]};
            align({long_rest.mean[0],long_rest.mean[1],long_rest.mean[2]});
            return true;
        }
        // P4 PT2 accelerometer low-pass, 25 Hz, followed by Mahony feedback.
        float k=dt/(dt+1.f/(2*3.14159265f*1.553773974f*25));
        lpf1=lpf1+(a+lpf1*(-1))*k;
        lpf2=lpf2+(lpf1+lpf2*(-1))*k;
        float len=lpf2.norm();
        if(recovered && len>.85f && len<1.2f){
            float error=lpf2.cross(attitude.up()).norm()/len;
            kp=error>.00001f?fminf(8.f,90*rad/error):8.f;
        }else if(len>.9f*gravity && len<1.1f*gravity){
            float angle=acosf(fmaxf(-1.f,fminf(1.f,lpf2.dot(attitude.up())/len)))/rad;
            kp=.25f*fmaxf(.05f,fminf(1.f,(8.f-angle)/5.f));
        }
        attitude.update(lpf2,rate,dt,kp);
        return false;
    }
};
}
