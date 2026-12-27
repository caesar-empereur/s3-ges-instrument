#include "../components/lib/lvgl/screen-rotation.h"
#include "../components/lib/gyro/fusion.h"
constexpr bool test_orientation(unsigned t) {
    constexpr imu::Vec up[]={{0,1,0},{1,0,0},{0,-1,0},{-1,0,0}};
    constexpr int axes[]={2,1,-2,-1};
    if(imu::screen_axis(2,t)!=axes[t] || imu::screen_axis(axes[t],4-t)!=2) return false;
    if(imu::manual_mount(up[t],t)!=2 || imu::mounting_axis(axes[t])!=axes[t]) return false;
    auto g=imu::body(up[t],imu::mounting_axis(0));
    imu::Filter f;
    f.align(g);
    for(int mode=0;mode<2;mode++){
        auto a=f.angles(g,mode,t);
        if(fabsf(a.x)>.01f || fabsf(a.y)>.01f) return false;
    }
    auto p=imu::body(up[t]*.8660254f+imu::Vec{0,0,.5f},2);
    auto r=imu::body(up[t]*.8660254f+up[(t+1)%4]*.5f,2);
    f.align(r);
    if(fabsf(f.angles(r,true,t).x-30)>.02f || fabsf(f.angles(p,false,t).y+30)>.02f) return false;
    for(int i=0;i<480;i++){
        auto a=screen::to_ui(i,479-i,t);
        auto b=screen::to_ui(a.x,a.y,4-t);
        if(b.x!=i || b.y!=479-i) return false;
        auto c=screen::to_ui(0,479,t);
        auto d=screen::to_ui(i,-i,t,0);
        if(a.x-c.x!=d.x || a.y-c.y!=d.y) return false;
    }
    return true;
}
static_assert(test_orientation(0) && test_orientation(1));
static_assert(test_orientation(2) && test_orientation(3));
static_assert(imu::manual_mount({0,0,1},3)==0 && imu::mounting_axis(127)==2);
// COM47, upright at 270 degrees. Legacy auto-learned -X added 90 degrees.
constexpr float roll270(int axis,bool fused) {
    auto g=imu::body({-.957f,-.001f,.141f},axis);
    imu::Filter f;
    f.align(g);
    return f.angles(g,fused,3).x;
}
static_assert(fabsf(roll270(-1,true)-90)<1);
static_assert(fabsf(roll270(imu::mounting_axis(0),true))<1);
static_assert(fabsf(roll270(imu::mounting_axis(0),false))<1);
static_assert(screen::to_ui(479,0,1).x==0 && screen::to_ui(479,0,1).y==0);

// Board held with the 90-degree menu text upright, captured on COM46.
constexpr auto live90=imu::Filter{}.angles(imu::body({.958f,-.011f,.189f},2),false,1);
static_assert(fabsf(live90.x)<1.f && fabsf(live90.y+11.16f)<.1f);
