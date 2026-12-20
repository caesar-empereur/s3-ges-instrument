#pragma once
#include "obd.h"
#include <ctime>
#include <algorithm>

namespace dashboard {
constexpr unsigned WHITE=0xf5f9ff,CYAN=0x00ffff,ORANGE=0xffbf00,RED=0xff2034;
struct Frame {
    int index;
    int needle=-1;
    int road=0;
    char field[9][16]{};
    unsigned alarm=0;
    bool operator==(const Frame &b)const{
        return index==b.index && needle==b.needle && road==b.road && alarm==b.alarm &&
            !memcmp(field,b.field,sizeof field);
    }
};
inline Frame compose(int index,float speed,const obd::Sample &s,uint32_t now,time_t utc){
    using namespace obd;
    Frame f{index};
    auto value=[&](Metric i){return s.get(i,now);};
    auto put=[&](int i,float v,int decimals=0){
        if(std::isfinite(v)) snprintf(f.field[i],16,"%.*f",decimals,v);
        else strcpy(f.field[i],"--");
    };
    float rpm=value(Rpm),temp=value(Coolant),volts=value(Volts);
    if(speed<0) speed=NAN;
    if(index<=4){
        bool tach=index==3;
        float main=tach?rpm:speed;
        put(0,speed);
        put(1,rpm);
        if(index==4){
            put(2,temp);put(3,volts,1);put(4,value(Fuel));
        }else if(std::isfinite(main)){
            float max=tach?9000.f:float(240<<index);
            f.needle=std::clamp(int(main*1080/max+.5f),0,1080);
        }
    }else if(index==5){
        if(utc>1700000000){
            utc+=8*3600;
            snprintf(f.field[0],16,"%02d:%02d",int(utc/3600%24),int(utc/60%60));
        }else strcpy(f.field[0],"--:--");
        put(1,temp);put(2,volts,1);put(3,value(Rate),1);
        unsigned seconds=s.driving/1000;
        if(s.stamp[Speed]){
            snprintf(f.field[4],16,"%02u:%02u:%02u",seconds/3600,seconds/60%60,seconds%60);
        }else strcpy(f.field[4],"--");
        put(5,s.stamp[Speed]?s.trip:NAN,2);
        put(6,value(Oil));put(7,value(Lambda)*14.7f,1);
        put(8,s.stamp[Speed]?s.bootTrip:NAN,2);
    }else{
        put(0,s.accel,1);put(1,s.brake,1);put(2,value(Map)-value(Baro));
        int valid=0;
        for(int i=0;i<Count;i++) if(i!=Volts && std::isfinite(value(Metric(i)))) valid++;
        put(3,s.online?float(valid):NAN);put(4,value(Codes));
        put(5,speed);put(6,volts,1);put(7,temp);put(8,rpm);
        f.alarm=(speed>=120?32:0)|(volts<11.8f?64:0)|(temp>=105?128:0)|(rpm>=7000?256:0);
    }
    return f;
}
inline uint16_t color(unsigned c){
    return ((c>>8)&0xf800)|((c>>5)&0x7e0)|((c>>3)&31);
}
using Damage=void(*)(int,int,int,int);
inline void render(uint16_t *out,const uint8_t *assets,const Frame &f,
                   const Frame *prev=nullptr, Damage dirty=nullptr){
    constexpr size_t bytes=480*480*2;
    const auto *base=reinterpret_cast<const uint16_t*>(assets+bytes*f.index);
    if(prev && prev->index!=f.index) prev=nullptr;
    if(!prev) memcpy(out,base,bytes);
    auto restore=[&](int x,int y,int w,int h){
        if(!prev) return;
        if(dirty) dirty(x,y,x+w-1,y+h-1);
        for(int r=y;r<y+h;r++) memcpy(out+r*480+x,base+r*480+x,w*2);
    };
    auto number=[&](int x,int y,int height,int width,int field,unsigned ink=WHITE){
        const char *s=f.field[field];
        bool sameColor=prev && !((prev->alarm^f.alarm)&(1u<<field));
        if(sameColor && !strcmp(s,prev->field[field])) return;
        int areaW=width,areaH=height;
        const bool big=height>48;
        const int w=big?96:30,h=big?160:48;
        const auto atlas=assets+bytes*7+(big?0:11*96*160);
        int count=strlen(s);
        if(!count) return;
        bool reuse=sameColor && size_t(count)==strlen(prev->field[field]);
        if(!reuse) restore(x-areaW/2,y-areaH/2,areaW,areaH);
        int advance=std::min(width/count,height*w/h);
        height=std::min(height,advance*h/w);
        x-=advance*count/2;y-=height/2;
        uint16_t fg=color(ink);
        for(;*s;s++,x+=advance){
            if(reuse){
                if(*s==prev->field[field][s-f.field[field]]) continue;
                restore(x,y,advance,height);
            }
            int glyph=*s=='-'?10:*s=='.'?11:*s==':'?12:*s-'0';
            if(glyph<0 || glyph>(big?10:12)) continue;
            auto mask=atlas+glyph*w*h;
            for(int row=0;row<height;row++){
                auto dst=out+(y+row)*480+x;
                auto src=mask+row*h/height*w;
                for(int j=0;j<advance;j++){
                    int a=src[j*w/advance]>>3;
                    if(a==31) dst[j]=fg;
                    else if(a){
                        unsigned bg=dst[j],b=32-a;
                        dst[j]=((((fg&0xf81f)*a+(bg&0xf81f)*b)>>5)&0xf81f) |
                               ((((fg&0x07e0)*a+(bg&0x07e0)*b)>>5)&0x07e0);
                    }
                }
            }
        }
    };
    if(f.index<=3){
        bool tach=f.index==3;
        number(240,221,142,256,0);
        if(tach) number(240,405,76,200,1,ORANGE);
        else number(240,405,46,168,1,ORANGE);
        const int old=prev?prev->needle:-1;
        if(old==f.needle) return;
        // The atlas stores each pixel's address once in clockwise order.
        // Only revisit the swept area and the previous/current red markers.
        constexpr size_t masks=11*96*160+13*30*48;
        const uint8_t *table=assets+bytes*7+masks,*points=table+1081*4;
        auto offset=[&](int step){
            uint32_t value;
            memcpy(&value,table+4*step,sizeof value);
            return value;
        };
        auto marker=[](int n){return std::clamp(n,7,1073);};
        int first=std::max(0,std::min(old,f.needle)-14);
        int end=std::min(1080,std::max(old,f.needle)+14);
        int left=480,right=-1,top=480,bottom=-1;
        // White tick marks on the idle band become dark ink on solid color.
        static constexpr unsigned colors[]={CYAN,ORANGE,RED};
        uint16_t fill[3][32];
        for(int k=0;k<3;k++)for(int j=0;j<32;j++){
            int light=32-j;
            unsigned c=colors[k];
            fill[k][j]=color((((c>>16)*light>>5)<<16) |
                            ((((c>>8)&255)*light>>5)<<8) | ((c&255)*light>>5));
        }
        const uint8_t *point=points+offset(first);
        for(int i=first;i<end;i++){
            int zone=i/360; // Three equal 90-degree sectors on both dials.
            int delta=abs(2*i+1-2*marker(f.needle));
            const uint8_t *limit=points+offset(i+1);
            for(;point<limit;point+=3){
                unsigned packed=point[0]|(point[1]<<8)|(point[2]<<16);
                int p=packed&0x3ffff;
                uint16_t pixel=base[p];
                if(f.needle>=0 && (packed>>18) && delta<=13){
                    pixel=delta<=7 ? color(0xff001e) : delta<=9 ? 0xffff : 0;
                }else if(i<f.needle){
                    unsigned ink=zone==0?pixel>>11:zone==1?pixel&31:(pixel>>6)&31;
                    pixel=fill[zone][ink];
                }
                out[p]=pixel;
                if(prev){
                    int x=p%480,y=p/480;
                    left=std::min(x,left);right=std::max(x,right);
                    top=std::min(y,top);bottom=std::max(y,bottom);
                }
            }
        }
        if(prev && dirty && right>=left) dirty(left,top,right,bottom);
    }else if(f.index==4){
        number(240,177,160,400,0);
        for(int i=0;i<4;i++)number(i%2?408:72,i<2?76:438,41,136,i+1);
        if(!prev || prev->road!=f.road){
            restore(187,348,106,132);
            for(int y=0;y<132;y++){
                // Perspective projection increases spacing near the driver.
                int phase=(y*1344/(y+42)-f.road+256)%256;
                if(phase>=130) continue;
                int d=10+38*y/132,half=1+y/60;
                for(int sign:{-1,1}){
                    int p=(348+y)*480+240+sign*d;
                    for(int i=-half;i<=half;i++) out[p+i]=color(0xffecd0);
                }
            }
        }
    }else{
        for(int i=0;i<9;i++)
            number(80+160*(i%3),102+160*(i/3),40,140,i,
                   f.alarm&(1u<<i)?RED:WHITE);
    }
}
}
