#include "../components/lib/gyro/attitude-response.h"
using namespace imu;
static_assert(smooth_angle(20,0,1.f/30) > 4.99f && smooth_angle(20,0,1.f/30)<5.01f);
static_assert(smooth_angle(30,0,1.f/30)>14.99f);
static_assert(smooth_angle(-179,179,1.f/30)>179.f);
static_assert(smooth_angle(.1f,0,1.f/30)<.005f);
constexpr bool impulse(){
    AngleResponse p;
    p.sample({},.005f,0,{});
    TiltGravity old;
    old.sample({0,0,1},.005f);
    Vec a{.20f,0,1},result{};
    for(int i=0;i<20;i++){
        result=p.sample(GyroHeading{}.angles(a),.005f,0,{});
        old.sample(a,.005f);
    }
    return result.y>GyroHeading{}.angles(old.gravity).y && result.y<atanf(.2f)/rad;
}
static_assert(impulse());
// Rotating the gyro alone must never tilt the displayed horizon.
constexpr bool independent_tilt(){
    GyroHeading heading;
    for(int i=0;i<200;i++) heading.update({60,0,0},.005f);
    auto level=heading.angles({0,0,1});
    if(fabsf(level.x)>.01f || fabsf(level.y)>.01f) return false;
    auto accel=heading.angles({.5f,0,1});
    if(fabsf(accel.y-26.565f)>.01f) return false;
    heading={.70710678f,0,0,.70710678f};
    heading.level({0,.5f,.8660254f});
    return fabsf(heading.yaw()+90.f)<.05f;
}
static_assert(independent_tilt());
