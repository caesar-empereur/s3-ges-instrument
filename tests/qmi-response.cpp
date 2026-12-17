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
        result=p.sample(Filter{}.angles(a,false),.005f,0,{});
        old.sample(a,.005f);
    }
    return result.y>Filter{}.angles(old.gravity,false).y && result.y<atanf(.2f)/rad;
}
static_assert(impulse());
constexpr bool recover(Vec seed){
    GravityFusion f;
    f.align(seed);
    Vec bias{};
    for(int i=1;i<630;i++) f.step({0,0,1},{},.005f,i*5,false,bias);
    return f.recovered && f.long_rest.stationary && f.attitude.up().z>.99999f;
}
static_assert(recover({0,1,0}));
static_assert(recover({0,0,-1}));

// Dynamic samples must interrupt the rest window. Then settle on the
// measured incline, not a forced zero, and keep relative yaw on alignment.
constexpr bool shake_and_settle(){
    GravityFusion f;
    f.align({0,0,1});
    Vec bias{};
    for(int i=1;i<=100;i++){
        if(f.step({.4f,0,1},{0,160,0},.005f,i*5,false,bias) || f.recovered)
            return false;
    }
    for(int i=101;i<=730;i++)
        f.step({.5f,0,.8660254f},{},.005f,i*5,false,bias);
    if(!f.long_rest.stationary || fabsf(f.attitude.angles({},true).y-30.f)>.05f)
        return false;
    f.attitude={.70710678f,0,0,.70710678f};
    f.align({0,.5f,.8660254f});
    return fabsf(f.attitude.angles({},true).z+90.f)<.05f;
}
static_assert(shake_and_settle());
