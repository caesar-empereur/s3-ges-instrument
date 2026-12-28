#pragma once
#include "obd.h"
#include <ctime>
#include <algorithm>

namespace dashboard {
constexpr unsigned WHITE=0xf5f9ff,CYAN=0x00ffff,ORANGE=0xffbf00,RED=0xff2034;
struct Frame {
    int index;
    int needle=-1;
    int theme=0;
    int road=0;
    char field[9][16]{};
    unsigned alarm=0;
    obd::Gear gear=obd::Gear::unknown;
    bool gpsOnly=false;
    bool operator==(const Frame &b)const{
        return gpsOnly==b.gpsOnly && gear==b.gear && index==b.index && needle==b.needle && theme==b.theme && road==b.road && alarm==b.alarm &&
            !memcmp(field,b.field,sizeof field);
    }
};
inline bool vin_tap(int x,int y,int dx,int dy,int scroll){
    return abs(dx)<=20 && abs(dy)<=20 && x>=4 && x<156 && y+scroll>=324 && y+scroll<476;
}
inline Frame compose(int index,float speed,const obd::Sample &s,uint32_t now,time_t utc,
                     int speed_limit=120,int rpm_limit=3000,bool gpsSpeed=false){
    using namespace obd;
    Frame f{index};
    auto value=[&](Metric i){return s.get(i,now);};
    auto put=[&](int i,float v,int decimals=0){
        if(std::isfinite(v)) snprintf(f.field[i],16,"%.*f",decimals,v);
        else strcpy(f.field[i],"--");
    };
    float rpm=value(Rpm),temp=value(Coolant),volts=value(Volts);
    // Only the text is rounded. Keep needle motion and alarm thresholds precise.
    const float display_rpm=std::round(rpm/100.f)*100.f;
    if(speed<0) speed=NAN;
    if(index<=4){
        bool tach=index==3;
        float main=tach?rpm:speed;
        put(0,speed);
        f.gpsOnly=index<3 && gpsSpeed;
        if(!f.gpsOnly){
            put(1,display_rpm);
            f.gear=s.current_gear(now);
        }
        if(index==4){
            put(2,temp);put(3,volts,1);put(4,value(Fuel));
        }else if(std::isfinite(main)){
            float max=tach?7000.f:float(240<<index);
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
        put(7,value(Lambda)*14.7f,1);
        put(8,s.stamp[Speed]?s.bootTrip:NAN,2);
    }else{
        put(0,s.accel,1);put(1,s.brake,1);put(2,value(Map)-value(Baro));
        int valid=0;
        for(int i=0;i<Count;i++) if(i!=Volts && std::isfinite(value(Metric(i)))) valid++;
        put(3,s.online?float(valid):NAN);put(4,value(Codes));
        put(5,speed);put(6,volts,1);put(7,temp);put(8,display_rpm);
        f.alarm=(speed>=speed_limit?32:0)|(volts<11.8f?64:0)|(temp>=105?128:0)|(rpm>=rpm_limit?256:0);
    }
    return f;
}
inline uint16_t color(unsigned c){
    return ((c>>8)&0xf800)|((c>>5)&0x7e0)|((c>>3)&31);
}
using Damage=void(*)(int,int,int,int);
constexpr unsigned zones[]={CYAN,0xffe600,RED};
constexpr size_t bytes=480*480*2;
constexpr size_t masks=11*96*160+13*30*48;
constexpr int gearWidth=152, gearHeight=96;
constexpr int gearX=(480-gearWidth)/2, gearY=480-gearHeight-8;
constexpr size_t gearBytes=gearWidth*gearHeight*2;
constexpr size_t captionBytes=152*64*2;
inline const uint8_t *atlas_captions(const uint8_t *assets){
    const uint8_t *table=assets+masks;
    uint32_t length;
    memcpy(&length,table+1080*4,sizeof length);
    return table+1081*4+((length+3)&~3u);
}
inline const uint8_t *captions(const uint8_t *assets){
    return atlas_captions(assets+bytes*7);
}
// Transform the existing background instead of storing extra full-screen images.
// The same transform restores the pixels behind changed digits and road markings.
inline void background(uint16_t *out,const uint16_t *base,const Frame &f,int x,int y,int w,int h){
    // Restoring a digit inside the dial or in the lower gap never touches
    // either coloured rail. Avoid testing every pixel for arc membership.
    const int dxMax=std::max(abs(2*x-479),abs(2*(x+w-1)-479));
    const int dyMax=std::max(abs(2*y-479),abs(2*(y+h-1)-479));
    const bool plain=!f.theme || f.index>4 || (f.index<4 &&
        (2*y-479>dxMax || dxMax*dxMax+dyMax*dyMax<302*302));
    for(int row=y;row<y+h;row++){
        int start=row*480+x;
        memcpy(out+start,base+start,w*2);
        if(plain) continue;
        if(f.index==4){
            for(int p=start;p<start+w;p++){
                unsigned c=base[p],r=c>>11,g=(c>>5)&63,b=c&31;
                if(f.theme==1){
                    unsigned intensity=(2*r+g+1)/2;
                    out[p]=(b<<11)|(intensity<<5)|(intensity>>1);
                }else out[p]=(r<<11)|(((g+2*b)/2)<<5)|b;
            }
            continue;
        }
        // Half-pixel coordinates match the antialiased arcs in assets.cjs.
        int dy=2*row-479;
        for(int col=x;col<x+w;col++){
            int dx=2*col-479;
            if(dy>abs(dx)) continue;
            int rr=dx*dx+dy*dy;
            if(!((rr>=302*302 && rr<314*314) || (rr>=458*458 && rr<474*474))) continue;
            int p=row*480+col;
            unsigned a=f.index==3?(base[p]&31):(base[p]>>11);
            if(a<2) continue;
            // Cross products with the 3000 and 6000 RPM rays (250.714 and
            // 366.429 degrees). The speedometer retains three equal arcs.
            int zone=f.index==3 ? (94388*dx<33028*dy ? 0 : 99371*dy>11196*dx ? 2 : 1)
                                : (dx<dy?0:dx> -dy?2:1);
            unsigned c=f.theme==2?0xb8bcbf:zones[zone];
            out[p]=color((((c>>16)*a/31)<<16)|((((c>>8)&255)*a/31)<<8)|((c&255)*a/31));
        }
    }
}
inline void render_layers(uint16_t *out,const uint16_t *base,const uint8_t *assets,const Frame &f,
                   const Frame *prev=nullptr, Damage dirty=nullptr){
    if(prev && (prev->index!=f.index || prev->theme!=f.theme || prev->gpsOnly!=f.gpsOnly)) prev=nullptr;
    if(!prev){
        if(out!=base) background(out,base,f,0,0,480,480);
        // The shipped dial bitmap includes the RPM caption at (240,359).
        // Extend the adjacent background across it without changing the asset partition.
        if(f.gpsOnly){
            for(int y=348;y<370;y++)
                std::fill_n(out+y*480+216,48,base[y*480+215]);
        }
        if(dirty) dirty(0,0,479,479);
    }
    auto restore=[&](int x,int y,int w,int h){
        if(!prev) return;
        if(dirty) dirty(x,y,x+w-1,y+h-1);
        background(out,base,f,x,y,w,h);
    };
    auto number=[&](int x,int y,int height,int width,int field,unsigned ink=WHITE){
        const char *s=f.field[field];
        bool sameColor=prev && !((prev->alarm^f.alarm)&(1u<<field));
        if(sameColor && !strcmp(s,prev->field[field])) return;
        const bool big=height>48;
        const int w=big?96:30,h=big?160:48;
        const auto atlas=assets+(big?0:11*96*160);
        int count=strlen(s);
        if(!count) return;
        int priorCount=prev?strlen(prev->field[field]):0;
        bool reuse=sameColor && count==priorCount;
        int advance=std::min(width/count,height*w/h);
        if(!reuse && prev){
            int span=std::min(width,std::max(count,priorCount)*(height*w/h));
            int top=big?height/16:0, bottom=big?height/5:0;
            restore(x-span/2,y-height/2+top,span,height-top-bottom);
        }
        height=std::min(height,advance*h/w);
        x-=advance*count/2;y-=height/2;
        // Non-transparent pixels in the 96x160 masks lie in [8,88) x [10,124).
        // Skip blank margins and reuse horizontal samples for all rows.
        const int left=big?advance/12:0, right=advance-left;
        const int top=big?height/16:0, bottom=big?(height*124+159)/160:height;
        uint8_t columns[96];
        for(int j=left;j<right;j++) columns[j]=j*w/advance;
        uint16_t fg=color(ink);
        for(;*s;s++,x+=advance){
            if(reuse){
                if(*s==prev->field[field][s-f.field[field]]) continue;
                restore(x+left,y+top,right-left,bottom-top);
            }
            int glyph=*s=='-'?10:*s=='.'?11:*s==':'?12:*s-'0';
            if(glyph<0 || glyph>(big?10:12)) continue;
            auto mask=atlas+glyph*w*h;
            for(int row=top;row<bottom;row++){
                auto dst=out+(y+row)*480+x;
                auto src=mask+row*h/height*w;
                for(int j=left;j<right;j++){
                    int a=src[columns[j]]>>3;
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
    if(!f.gpsOnly && f.index<=4 && (!prev || f.gear!=prev->gear)){
        auto tile=atlas_captions(assets)+7*captionBytes+unsigned(f.gear)*gearBytes;
        restore(gearX,gearY,gearWidth,gearHeight);
        for(int row=0;row<gearHeight;row++){
            auto src=reinterpret_cast<const uint16_t*>(tile)+row*gearWidth;
            auto dst=out+(gearY+row)*480+gearX;
            // All tiles share the same rounded outline. Preserve the themed corners.
            for(int j=0;j<gearWidth;j++) if(src[j]) dst[j]=src[j];
        }
    }
    if(f.index<=3){
        bool solid=f.theme==2;
        number(240,216,130,246,0);
        if(!f.gpsOnly) number(240,327,48,148,1,ORANGE);
        const int old=prev?prev->needle:-1;
        if(old==f.needle) return;
        // The atlas stores each pixel's address once in clockwise order.
        // Only revisit the swept area and the previous/current red markers.
        const uint8_t *table=assets+masks,*points=table+1081*4;
        auto offset=[&](int step){
            uint32_t value;
            memcpy(&value,table+4*step,sizeof value);
            return value;
        };
        auto marker=[](int n){return std::clamp(n,7,1073);};
        // Two major speed divisions = 45 degrees. Restore the entire old
        // tail even when the speed decreases or the data becomes stale.
        constexpr int trail=180,head=24;
        int lo=std::min(old,f.needle);
        if(!solid && lo<0) lo=std::max(old,f.needle);
        int first=std::max(0,lo-(solid?14:trail));
        int end=std::min(1080,std::max(old,f.needle)+14);
        int left=480,right=-1,top=480,bottom=-1;
        // White tick marks on the idle band become dark ink on solid color.
        uint16_t fill[3][32];
        if(!solid){
            const unsigned hot=color(0xff4818);
            // Recover white antialias coverage above the grey base (#383c40).
            for(int red=0;red<32;red++){
                unsigned ink=(std::max(0,red-7)*31+12)/24;
                unsigned g=(((hot>>5)&63)*(31-ink)+63*ink+15)/31;
                unsigned b=((hot&31)*(31-ink)+31*ink+15)/31;
                fill[0][red]=(31<<11)|(g<<5)|b;
            }
        }
        for(int k=0;solid && k<3;k++)for(int j=0;j<32;j++){
            int light=32-std::max(0,j-7)*32/24;
            unsigned c=zones[k];
            fill[k][j]=color((((c>>16)*light>>5)<<16) |
                            ((((c>>8)&255)*light>>5)<<8) | ((c&255)*light>>5));
        }
        const uint8_t *point=points+offset(first);
        const unsigned plain=1u<<(19+f.index);
        const int tip=marker(f.needle);
        for(int i=first;i<end;i++){
            int zone=f.index==3 ? (i<463?0:i<926?1:2) : i/360;
            int distance=f.needle-i;
            unsigned strength=std::clamp((trail-distance)*256/(trail-head),0,256);
            int delta=abs(2*i+1-2*tip);
            bool line=f.needle>=0 && delta<=13;
            bool fading=!solid && distance>0 && strength>0;
            const uint16_t needle=color(delta<=11?0xff3210:0x501400);
            // Most pixels in one slice have the same original colour. Blend
            // those only once; preserve the exact antialiasing on tick labels.
            auto blend=[&](uint16_t pixel){
                unsigned ink=pixel>>11,hot=fill[0][ink],cold=256-strength;
                unsigned r=(ink*cold+31*strength+128)>>8;
                unsigned g=(((pixel>>5)&63)*cold+((hot>>5)&63)*strength+128)>>8;
                unsigned b=((pixel&31)*cold+(hot&31)*strength+128)>>8;
                return uint16_t((r<<11)|(g<<5)|b);
            };
            const uint16_t grey=color(0x383c40);
            const uint16_t common=line?needle:fading?blend(grey):
                solid && i<f.needle?fill[zone][grey>>11]:grey;
            const uint8_t *limit=points+offset(i+1);
            for(;point<limit;point+=3){
                unsigned packed=point[0]|(point[1]<<8)|(point[2]<<16);
                int p=packed&0x3ffff;
                uint16_t pixel=common;
                if(!(packed&plain)){
                    pixel=base[p];
                    if(line){
                        if((packed&(1u<<18)) || (pixel>>11)<18) pixel=needle;
                    }else if(fading) pixel=blend(pixel);
                    else if(solid && i<f.needle) pixel=fill[zone][pixel>>11];
                }
                out[p]=pixel;
                if(prev && (packed&(1u<<23))){
                    int x=p%480,y=p/480;
                    left=std::min(x,left);right=std::max(x,right);
                    top=std::min(y,top);bottom=std::max(y,bottom);
                }
            }
            // Split long sweeps so a curved tail doesn't flush its empty centre.
            if(prev && dirty && (i-first+1)%90==0 && right>=left){
                dirty(left,top,right,bottom);
                left=top=480;
                right=bottom=-1;
            }
        }
        if(prev && dirty && right>=left) dirty(left,top,right,bottom);
    }else if(f.index==4){
        number(240,177,160,400,0);
        constexpr int centers[]={72,350,72,408};
        for(int i=0;i<4;i++)number(centers[i],i<2?76:438,41,136,i+1);
        if(!prev || prev->road!=f.road){
            // Stop the animated road layer at the top edge of the gear badge.
            constexpr int top=302, depth=gearY-top;
            restore(187,top,106,depth);
            for(int y=0;y<depth;y++){
                // Perspective projection increases spacing near the driver.
                int phase=(y*1024/(y+40)-f.road+256)%256;
                if(phase>=130) continue;
                int d=10+22*y/depth,half=1+y/40;
                for(int sign:{-1,1}){
                    int p=(top+y)*480+240+sign*d;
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
// Host previews and regression tests use the original packed file.
inline void render(uint16_t *out,const uint8_t *assets,const Frame &f,
                   const Frame *prev=nullptr, Damage dirty=nullptr){
    render_layers(out,reinterpret_cast<const uint16_t*>(assets+bytes*f.index),
                  assets+bytes*7,f,prev,dirty);
}
}
