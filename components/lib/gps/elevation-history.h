#pragma once
#include "gpsdata.h"
#include <cstdio>
#include <cstring>

namespace elevation {
struct History {
    static constexpr unsigned interval=30000, count=121;
    static constexpr int16_t missing=INT16_MIN;
    int16_t samples[count]{};
    unsigned size=0;
    uint32_t last=0, revision=0;
    int startSeconds=0;

    void update(const gps_data_t &gps,uint32_t now){
        const bool valid=gps.fix_valid && gps.altitude_valid;
        if(!size){
            int h,m,s;
            if(!valid || !gps.utc_time[0] ||
               std::sscanf(gps.utc_time+11,"%2d:%2d:%2d",&h,&m,&s)!=3 ||
               h<0 || h>=24 || m<0 || m>=60 || s<0 || s>=60) return;
            startSeconds=h*3600+m*60+s;
            last=now;
            samples[size++]=gps.altitude;
            ++revision;
            return;
        }
        const unsigned steps=(now-last)/interval;
        if(!steps) return;
        last+=steps*interval;
        unsigned total=size+steps;
        if(total>count){
            unsigned drop=total-count;
            startSeconds=(startSeconds+drop*30)%86400;
            if(drop<size) std::memmove(samples,samples+drop,(size-drop)*sizeof(*samples));
            size=drop<size?size-drop:0;
            total=count;
        }
        while(size<total) samples[size++]=missing;
        if(valid) samples[size-1]=gps.altitude;
        ++revision;
    }
    void tickLabel(unsigned tick,char (&text)[6])const{
        int minutes=(startSeconds/60+int(tick)*30)%1440;
        std::snprintf(text,sizeof text,"%02d:%02d",minutes/60,minutes%60);
    }
};
}
