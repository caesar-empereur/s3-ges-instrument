#pragma once
#include <cmath>

namespace imu {
struct Vec {
    float x,y,z;
    constexpr Vec operator+(Vec b) const {return {x+b.x,y+b.y,z+b.z};}
    constexpr Vec operator*(float k) const {return {x*k,y*k,z*k};}
    constexpr float dot(Vec b) const {return x*b.x+y*b.y+z*b.z;}
    constexpr Vec cross(Vec b) const {return {y*b.z-z*b.y,z*b.x-x*b.z,x*b.y-y*b.x};}
    constexpr float norm() const {return sqrtf(dot(*this));}
};

// Board is vertical. Snap to a PCB axis, never absorb the actual tilt.
// Upright hardware check: +Y up, -Z forward. Flip both horizontal axes
// together to preserve handedness and relative heading.
constexpr float forward_sign=-1;
// Fixed PCB orientation. Only an explicit remount can override it.
constexpr int mounting_axis(int manual) {
    return manual==1 || manual==-1 || manual==-2 ? manual : 2;
}
constexpr int detect_up(Vec a) {
    if(fabsf(a.z)>.35f || fmaxf(fabsf(a.x),fabsf(a.y))<.90f) return 0;
    return fabsf(a.x)>fabsf(a.y) ? (a.x>0?1:-1) : (a.y>0?2:-2);
}
constexpr Vec body(Vec v,int axis) {
    Vec up={float(axis==1)-float(axis==-1),float(axis==2)-float(axis==-2),0};
    Vec forward={0,0,forward_sign};
    return {forward.dot(v),up.cross(forward).dot(v),up.dot(v)};
}

// Measured upright: +Y at 0 degrees, +X at 90 degrees.
// Convert the observed installation back to the unrotated board once.
constexpr int screen_axis(int axis,unsigned turns) {
    for(unsigned i=0;i<(turns&3u);++i)
        axis=axis==2?1:axis==1?-2:axis==-2?-1:axis==-1?2:0;
    return axis;
}
constexpr int manual_mount(Vec a,unsigned turns) {
    return screen_axis(detect_up(a), (4-turns)&3);
}
constexpr Vec screen_gravity(Vec g,unsigned turns) {
    // Roll about the screen normal. The forward axis and heading do not move.
    switch(turns&3u){
        case 1: return {g.x,g.z,-g.y};
        case 2: return {g.x,-g.y,-g.z};
        case 3: return {g.x,-g.z,g.y};
        default: return g;
    }
}

constexpr float rad=0.01745329252f;
// Accelerometer-only tilt: smooth the gravity vector before atan2 so
// crossing +/-180 degrees cannot average two angles into a false level.
struct TiltGravity {
    Vec gravity{};
    bool ready=false;
    constexpr Vec sample(Vec a,float dt) {
        float len=a.norm();
        if(len<.65f || len>1.35f) return gravity;
        a=a*(1.f/len);
        if(!ready || dt>.25f) {
            gravity=a;
            ready=true;
        } else if(dt>0) {
            float alpha=dt/(.095f+dt);
            gravity=gravity+(a+gravity*(-1))*alpha;
        }
        return gravity;
    }
};
// The G meter tracks gravity separately from the accelerometer-only horizon.
struct GForce {
    Vec up{}, filtered{};
    unsigned rotation=4;
    constexpr Vec sample(Vec acc,Vec dps,Vec initial,float dt,unsigned turns){
        if(rotation!=turns || dt>=.05f || dt<=0){
            rotation=turns;
            up=initial;
            filtered={};
        }else{
            up=up+up.cross(dps)*(dt*rad);
            up=up*(1.f/up.norm());
            Vec error=acc+up*(-1);
            if(error.norm()<.045f){
                up=up+error*(dt/(1.5f+dt));
                up=up*(1.f/up.norm());
            }
        }
        Vec linear=screen_gravity(acc+up*(-1),turns);
        filtered=filtered+(linear+filtered*(-1))*(dt/(.075f+dt));
        // Inertial load opposes vehicle acceleration. Body axes are forward
        // and left, so braking moves the dot up and a left turn moves it right.
        return {filtered.y,filtered.x,0};
    }
};
// Gyro integration is used for relative heading, never for displayed tilt.
struct GyroHeading {
    float w=1,x=0,y=0,z=0;
    constexpr void align(Vec a) {
        float r=atan2f(a.y,a.z)*.5f;
        float p=atan2f(-a.x,hypotf(a.y,a.z))*.5f;
        w=cosf(r)*cosf(p); x=sinf(r)*cosf(p);
        y=cosf(r)*sinf(p); z=-sinf(r)*sinf(p);
    }
    constexpr Vec up() const {return {2*(x*z-w*y),2*(w*x+y*z),1-2*(x*x+y*y)};}
    constexpr void update(Vec gyro,float dt) {
        Vec rate=gyro*rad;
        Vec q={x,y,z};
        Vec dq=(rate*w+q.cross(rate))*(.5f*dt);
        w-=.5f*dt*q.dot(rate);
        x+=dq.x; y+=dq.y; z+=dq.z;
        float k=1/sqrtf(w*w+x*x+y*y+z*z);
        w*=k; x*=k; y*=k; z*=k;
    }
    constexpr float yaw() const {
        return -atan2f(2*(w*z+x*y),1-2*(y*y+z*z))/rad;
    }
    constexpr void level(Vec a) {
        float half=-yaw()*rad*.5f;
        align(a);
        GyroHeading q=*this;
        float c=cosf(half),s=sinf(half);
        *this={c*q.w-s*q.z,c*q.x-s*q.y,c*q.y+s*q.x,c*q.z+s*q.w};
    }
    constexpr Vec angles(Vec acc,unsigned turns=0) const {
        Vec g=screen_gravity(acc,turns);
        return {-atan2f(g.y,g.z)/rad,atan2f(g.x,hypotf(g.y,g.z))/rad,yaw()};
    }
};
}
