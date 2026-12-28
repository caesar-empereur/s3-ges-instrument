#include "../components/lib/speed/dashboard.h"
#include "../components/lib/speed/theme.h"
#include "../components/lib/speed/needle.h"
#include <cassert>
static uint8_t assets[3750204+12*dashboard::gearBytes];
static uint16_t frame[480*480];
static uint16_t incremental[480*480];
static bool damaged[480*480];
static void mark(int x,int y,int right,int bottom){
    assert(x>=0 && y>=0 && right<480 && bottom<480);
    for(int j=y;j<=bottom;j++)for(int i=x;i<=right;i++) damaged[j*480+i]=true;
}
int main(){
    assert(dashboard::vin_tap(80,400,0,0,0));
    assert(dashboard::vin_tap(80,80,2,3,320));
    assert(!dashboard::vin_tap(80,400,0,-45,0));
    assert(!dashboard::vin_tap(80,400,0,0,480));
    assert(!dashboard::vin_tap(240,400,0,0,0));
    dashboard::Needle needle;
    assert(needle.update(0,100,100)==0);
    assert(needle.update(300,140,140)==0 && needle.duration==50);
    assert(needle.update(300,140,165)==150);
    assert(needle.update(100,180,180)==240);
    assert(needle.update(100,180,230)==100);
    assert(needle.update(-1,0,300)==-1);
    assert(needle.update(0,400,400)==0);
    assert(needle.update(300,650,650)==0 && needle.duration==300);
    assert(needle.update(300,650,900)==250);
    assert(needle.update(1000,910,910,true)==1000);
    assert(needle.update(0,0xfffffff0,0xfffffff0,true)==0);
    assert(needle.update(100,24,24)==0 && needle.duration==50);
    assert(needle.update(100,24,74)==100);
    FILE *src=fopen("components/lib/speed/dash.bin","rb");
    assert(src && fread(assets,1,sizeof assets,src)==sizeof assets);
    assert(fgetc(src)==EOF);
    fclose(src);
    assert(dashboard::captions(assets)+7*dashboard::captionBytes+12*dashboard::gearBytes==assets+sizeof assets);
    const auto *digits=assets+dashboard::bytes*7;
    for(int glyph=0;glyph<11;glyph++) for(int y=0;y<160;y++) for(int x=0;x<96;x++){
        if(digits[(glyph*160+y)*96+x]>>3)
            assert(x>=8 && x<88 && y>=10 && y<124);
    }
    // Check every packed slice, including the pixels skipped by the fast path.
    const auto *offsets=assets+dashboard::bytes*7+dashboard::masks;
    const auto *points=offsets+1081*4;
    uint32_t start=0;
    for(int slice=0;slice<1080;slice++){
        uint32_t end;
        memcpy(&end,offsets+(slice+1)*4,4);
        assert(end>start && end%3==0 && points+end<=dashboard::captions(assets));
        int left=480,right=-1,top=480,bottom=-1;
        for(auto j=start;j<end;j+=3){
            unsigned packed=points[j]|points[j+1]<<8|points[j+2]<<16;
            int p=packed&0x3ffff;
            assert(p<480*480);
            for(int dial=0;dial<4;dial++){
                uint16_t pixel;
                memcpy(&pixel,assets+dashboard::bytes*dial+p*2,2);
                assert(bool(packed&(1u<<(19+dial)))==(pixel==dashboard::color(0x383c40)));
            }
            if(packed&(1u<<23)){
                left=std::min(left,p%480);right=std::max(right,p%480);
                top=std::min(top,p/480);bottom=std::max(bottom,p/480);
            }
        }
        for(auto j=start;j<end;j+=3){
            int p=(points[j]|points[j+1]<<8|points[j+2]<<16)&0x3ffff;
            assert(left<=p%480 && p%480<=right && top<=p/480 && p/480<=bottom);
        }
        start=end;
    }
    dashboard::Themes t;
    using dashboard::Choice;
    for(int page:{6,9,10}){
        assert(t.value(page)==0);
        assert(t.touch(page,240,81,0,90)==Choice::none);
        assert(t.touch(page,240,20,80,70)==Choice::none);
        assert(t.touch(page,240,20,0,90)==Choice::none);
        t.apply(page,Choice::open);
        assert(t.caption()==(page==6?0:page==9?1:4));
        assert(t.touch(page,240,20,100,0)==Choice::consume);
        t.apply(page,t.touch(page,120,240,0,0));
        assert(t.value(page)==2);
        t.apply(page,t.touch(page,50,90,0,0));
        assert(t.value(page)==0 && t.current<0);
        t.apply(page,Choice::open);
        t.apply(page,t.touch(page,350,240,0,0));
        assert(t.caption()==(page==10?5:2));
        t.apply(page,t.touch(page,240,240,0,0));
        assert(t.value(page)==1 && t.current<0);
        t.apply(page,Choice::open);
        t.apply(page,t.touch(page,240,240,0,80));
        assert(t.value(page)==2);
        t.apply(page,Choice::cancel);
        assert(t.value(page)==1);
    }
    assert(t.touch(11,240,20,0,100)==Choice::none);
    assert(dashboard::zones[1]==0xffe600);
    auto road=dashboard::compose(4,0,{},200,0);
    for(int theme:{0,1,2}){
        road.theme=theme;
        dashboard::render(frame,assets,road);
        // The sky just above KM/H should be dim; keep the horizon bright.
        auto sky=frame[230*480+160], glow=frame[292*480+160];
        for(int x:{72,408}){
            auto bg=frame[438*480+x];
            assert((bg>>11)<=6 && ((bg>>5)&63)<=12 && (bg&31)<=6);
        }
        // No label or bright glow underneath the top-right battery overlay.
        for(int y=9;y<=31;y++) for(int x=394;x<445;x++)
            assert(frame[y*480+x]==frame[0]);
        if(theme==1){
            assert((glow&31)==((glow>>6)&31) && (glow&31)>20);
            assert((sky&31)<=3);
        }else assert((sky>>11)<=3 && (glow>>11)>20);
    }
    obd::Sample s;
    s.online=true;
    s.gear=obd::Gear::d6;
    s.gear_at=100;
    float v[]={129,4124,92,14.6,80,7.6,1,156,101,0};
    for(int i=0;i<obd::Count;i++){ s.value[i]=v[i];s.stamp[i]=100; }
    s.driving=4530000; s.trip=123.45; s.bootTrip=234.56; s.accel=8.3; s.brake=4.2;
    // A connected adapter must not leak gear/RPM into a GPS speedometer.
    for(int range=0;range<3;range++) for(int theme=0;theme<3;theme++){
        auto car=dashboard::compose(range,129,s,200,0);
        auto gps=dashboard::compose(range,129,s,200,0,120,3000,true);
        car.theme=gps.theme=theme;
        assert(!(car==gps) && gps.needle==car.needle && !strcmp(gps.field[0],"129"));
        assert(!gps.field[1][0] && gps.gear==obd::Gear::unknown);
        assert(!strcmp(car.field[1],"4100") && car.gear==obd::Gear::d6);
        dashboard::render(incremental,assets,car);
        dashboard::render(incremental,assets,gps,&car);
        dashboard::render(frame,assets,gps);
        assert(!memcmp(frame,incremental,sizeof frame));
        for(int y=303;y<472;y++) for(int x=164;x<316;x++){
            auto p=y*480+x;
            if(y>=348 && y<370 && x>=216 && x<264)
                assert(frame[p]<0x2000); // no baked-in RPM
            else assert(frame[p]==reinterpret_cast<const uint16_t*>(assets+range*dashboard::bytes)[p]);
        }
        dashboard::render(incremental,assets,car,&gps);
        dashboard::render(frame,assets,car);
        assert(!memcmp(frame,incremental,sizeof frame));
    }
    for(int index:{3,4,5,6})
        assert(dashboard::compose(index,129,s,200,0)==dashboard::compose(index,129,s,200,0,120,3000,true));
    auto out=fopen("build/dashboard/preview.raw","wb");
    assert(out);
    for(int k=0;k<7;k++){
        auto f=dashboard::compose(k<3?0:k==3?3:4,194,s,200,1735721700);
        f.theme=k<3?k:k==3?0:k-4;
        assert(f.gear==obd::Gear::d6);
        dashboard::render(frame,assets,f);
        fwrite(frame,1,sizeof frame,out);
    }
    fclose(out);
    assert(dashboard::compose(3,129,s,200,0).needle==636);
    assert(dashboard::compose(0,240,s,200,0).needle==1080);
    assert(dashboard::compose(0,-1,s,200,0).needle==-1);
    assert(dashboard::compose(6,129,s,200,0).alarm==288);
    for(int page:{0,1,2,3,4,6}){
        int field=page==6?8:1;
        s.value[obd::Rpm]=3149.75f;
        assert(!strcmp(dashboard::compose(page,129,s,200,0).field[field],"3100"));
        s.value[obd::Rpm]=3150;
        assert(!strcmp(dashboard::compose(page,129,s,200,0).field[field],"3200"));
        assert(!strcmp(dashboard::compose(page,129,s,4000,0).field[field],"--"));
    }
    s.value[obd::Rpm]=2999;
    assert(!(dashboard::compose(6,129,s,200,0).alarm&256));
    s.value[obd::Rpm]=7000;
    s.value[obd::Volts]=11.7;
    s.value[obd::Coolant]=105;
    assert(dashboard::compose(6,120,s,200,0).alarm==480);
    assert((dashboard::compose(6,120,s,200,0,130,9000).alarm & (32|256))==0);
    assert(dashboard::compose(3,129,s,200,0).needle==1080);
    s.value[obd::Rpm]=3000;
    assert(dashboard::compose(3,129,s,200,0).needle==463);
    s.value[obd::Rpm]=6000;
    assert(dashboard::compose(3,129,s,200,0).needle==926);
    assert(dashboard::compose(6,129,s,200,0).alarm&256);
    s.value[obd::Rpm]=8000;
    auto over=dashboard::compose(3,129,s,200,0);
    assert(over.needle==1080 && !strcmp(over.field[1],"8000"));
    s.value[obd::Rpm]=6000;
    for(int index:{0,1,2,3}){
        auto dial=dashboard::compose(index,0,s,200,0);
        for(int theme:{0,1,2}){
            dial.theme=theme;
            dial.needle=0;
            dashboard::render(frame,assets,dial);
            for(int d:{224,226,249,252,314,316,365,368}){
                unsigned ink=theme==0?(index==3?dashboard::CYAN:0xffdf00):
                             theme==1?dashboard::zones[index==3?(d<251?0:d<367?1:2):(d-135)/90]:0xb8bcbf;
                double a=d*3.141592653589793/180;
                for(int r:{154,233}){
                    int p=int(240+r*sin(a))*480+int(240+r*cos(a));
                    assert(frame[p]==dashboard::color(ink));
                }
            }
        }
        for(int degrees:{169,260,332,381}){
            double a=degrees*3.141592653589793/180;
            int p=int(240+196*sin(a))*480+int(240+196*cos(a));
            for(int theme:{0,1,2}){
                dial.theme=theme;
                dial.needle=0;
                dashboard::render(frame,assets,dial);
                if(theme!=2){
                    auto base=frame[p];
                    assert(base==dashboard::color(0x383c40));
                    dial.needle=(degrees-135)*4+14;
                    dashboard::render(frame,assets,dial);
                    auto bright=frame[p];
                    assert(bright==dashboard::color(0xff4818));
                    dashboard::render(frame,assets,dial,&dial);
                    assert(frame[p]==bright);
                    if(degrees==381) continue; // Less than 45 degrees remain.
                    dial.needle+=90;
                    dashboard::render(frame,assets,dial);
                    assert(base<frame[p] && frame[p]<bright);
                    dial.needle+=90;
                    dashboard::render(frame,assets,dial);
                    assert(frame[p]==base);
                    continue;
                }
                unsigned expected=dashboard::zones[index==3?(degrees<251?0:degrees<367?1:2):(degrees-135)/90];
                dial.needle=1080;
                dashboard::render(frame,assets,dial);
                assert(frame[p]==dashboard::color(expected));
            }
        }
    }
    for(int i=0;i<7;i++){
        dashboard::render(frame,assets,dashboard::compose(i,-1,{},200,0));
        auto full=dashboard::compose(i,960,s,200,0);
        dashboard::render(frame,assets,full);
        if(i==6){
            memcpy(incremental,assets+i*dashboard::bytes,dashboard::bytes);
            dashboard::render_layers(incremental,incremental,assets+7*dashboard::bytes,full);
            assert(!memcmp(frame,incremental,sizeof frame));
        }
    }
    for(int page=0;page<=4;page++){
        auto prior=dashboard::compose(page,-1,{},200,0);
        dashboard::render(incremental,assets,prior); memcpy(frame,incremental,sizeof frame);
        for(int theme:{0,1,2,0}) for(int tick:{0,1,7,44,45,180,359,360,449,450,462,463,464,540,719,720,735,840,900,925,926,927,1079,1080,540,14,0,-1}){
            s.value[obd::Rpm]=tick*7000.f/1080;
            s.gear=obd::Gear(abs(tick)%12);
            s.gear_at=100;
            float speed=tick*float(page<3?240<<page:240)/1080;
            auto f=dashboard::compose(page,speed,tick<0?obd::Sample{}:s,200,0);
            if(page==4) f.road=(tick+1)%256;
            f.theme=theme;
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
                assert(frame[y*480+x]==dashboard::color(0xff3210));
            }
            prior=f;
        }
    }
}
