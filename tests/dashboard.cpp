#include "../components/lib/speed/dashboard.h"
#include <cassert>
static uint8_t assets[3614011];
static uint16_t frame[480*480];
static uint16_t incremental[480*480];
static bool damaged[480*480];
static void mark(int x,int y,int right,int bottom){
    assert(x>=0 && y>=0 && right<480 && bottom<480);
    for(int j=y;j<=bottom;j++)for(int i=x;i<=right;i++) damaged[j*480+i]=true;
}
int main(){
    FILE *src=fopen("components/lib/speed/dash.bin","rb");
    assert(src && fread(assets,1,sizeof assets,src)==sizeof assets);
    fclose(src);
    obd::Sample s;
    s.online=true;
    float v[]={129,4124,92,14.6,80,98,7.6,1,156,101,0};
    for(int i=0;i<obd::Count;i++){ s.value[i]=v[i];s.stamp[i]=100; }
    s.driving=4530000; s.trip=123.45; s.bootTrip=234.56; s.accel=8.3; s.brake=4.2;
    auto out=fopen("build/dashboard/preview.raw","wb");
    assert(out);
    for(int i:{0,3,4,5,6,1,2}){
        auto f=dashboard::compose(i,129,s,200,1735721700);
        dashboard::render(frame,assets,f);
        fwrite(frame,1,sizeof frame,out);
    }
    fclose(out);
    assert(dashboard::compose(3,129,s,200,0).needle==495);
    assert(dashboard::compose(0,240,s,200,0).needle==1080);
    assert(dashboard::compose(0,-1,s,200,0).needle==-1);
    assert(dashboard::compose(6,129,s,200,0).alarm==32);
    s.value[obd::Rpm]=7000;
    s.value[obd::Volts]=11.7;
    s.value[obd::Coolant]=105;
    assert(dashboard::compose(6,120,s,200,0).alarm==480);
    assert(dashboard::compose(3,129,s,200,0).needle==840);
    s.value[obd::Rpm]=3000;
    assert(dashboard::compose(3,129,s,200,0).needle==360);
    s.value[obd::Rpm]=6000;
    assert(dashboard::compose(3,129,s,200,0).needle==720);
    assert(!(dashboard::compose(6,129,s,200,0).alarm&256));
    for(int index:{0,1,2,3}){
        auto dial=dashboard::compose(index,0,s,200,0);
        for(int degrees:{169,260,332,381}){
            double a=degrees*3.141592653589793/180;
            int p=int(240+196*sin(a))*480+int(240+196*cos(a));
            unsigned expected=degrees<225?dashboard::CYAN:
                degrees<315?dashboard::ORANGE:dashboard::RED;
            dial.needle=0;
            dashboard::render(frame,assets,dial);
            assert(frame[p]!=dashboard::color(expected));
            dial.needle=1080;
            dashboard::render(frame,assets,dial);
            assert(frame[p]==dashboard::color(expected));
        }
    }
    for(int i=0;i<7;i++){
        dashboard::render(frame,assets,dashboard::compose(i,-1,{},200,0));
        dashboard::render(frame,assets,dashboard::compose(i,960,s,200,0));
    }
    for(int page=0;page<=4;page++){
        auto prior=dashboard::compose(page,-1,{},200,0);
        dashboard::render(incremental,assets,prior); memcpy(frame,incremental,sizeof frame);
        for(int tick:{0,1,7,180,359,360,540,719,720,735,840,900,1079,1080,540,14,0,-1}){
            s.value[obd::Rpm]=tick*9000.f/1080;
            float speed=tick*float(page<3?240<<page:240)/1080;
            auto f=dashboard::compose(page,speed,tick<0?obd::Sample{}:s,200,0);
            if(page==4) f.road=(tick+1)%256;
            assert(!strcmp(f.field[0],dashboard::compose(0,speed,s,200,0).field[0]));
            assert(page==4 || f.needle==tick);
            memset(damaged,0,sizeof damaged);
            dashboard::render(incremental,assets,f,&prior,mark);
            for(int i=0;i<480*480;i++) assert(damaged[i] || incremental[i]==frame[i]);
            dashboard::render(frame,assets,f);
            assert(!memcmp(frame,incremental,sizeof frame));
            if(page<4 && tick>=0){
                // Check the red marker against the dial's physical x/y axes.
                double a=(135+.25*std::clamp(tick,7,1073))*3.141592653589793/180;
                int x=int(240+216*cos(a)),y=int(240+216*sin(a));
                assert(frame[y*480+x]==dashboard::color(0xff001e));
            }
            prior=f;
        }
    }
}
