#include "../components/lib/gyro/fusion.h"
using namespace imu;
constexpr bool near(float a, float b) { return fabsf(a-b)<.02f; }
constexpr bool upright(Vec a,int axis){
    Vec g=body(a,axis);
    Vec x=body({1,0,0},axis), y=body({0,1,0},axis), z=body({0,0,1},axis);
    Filter f;
    f.align(g);
    Vec reading=f.angles(g,true);
    return detect_up(a)==axis && g.z==1 && near(x.cross(y).dot(z),1)
        && near(reading.x,0) && near(reading.y,0);
}
static_assert(upright({1,0,0},1) && upright({-1,0,0},-1));
static_assert(upright({0,1,0},2) && upright({0,-1,0},-2));
static_assert(detect_up({0,0,1})==0);
constexpr Vec rotate(Vec gyro){
    Filter f;
    for(int i=0;i<200;i++) f.update({0,0,1},gyro,.005f,0);
    return f.angles({},true);
}
static_assert(near(rotate({30,0,0}).x,-30));
static_assert(near(rotate({0,-25,0}).y,25));
static_assert(near(rotate({0,0,-45}).z,45));
static_assert(near(Filter{}.angles({.5f,0,.8660254f},false).y,30));
static_assert(near(Filter{}.angles({0,-.5f,.8660254f},false).x,30));

// Actual QMI raw axes on the Waveshare board, including installation transform.
static_assert(near(Filter{}.angles(body({.5f,.8660254f,0},2),false).x,30));
static_assert(near(Filter{}.angles(body({0,.8660254f,.5f},2),false).y,-30));
static_assert(near(rotate(body({0,0,30},2)).x,30));
static_assert(near(rotate(body({-25,0,0},2)).y,-25));
static_assert(near(rotate(body({0,-45,0},2)).z,45));

constexpr bool tilt_response(){
    TiltGravity tilt;
    tilt.sample({0,0,1},.005f);
    auto impulse=tilt.sample({.5f,0,.8660254f},.005f);
    if(Filter{}.angles(impulse,false).y>2.f) return false;
    if(tilt.sample({2,0,1},.005f).x!=impulse.x) return false;
    for(int i=0;i<180;i++) tilt.sample({.5f,0,.8660254f},.005f);
    return near(Filter{}.angles(tilt.gravity,false).y,30);
}
static_assert(tilt_response());
