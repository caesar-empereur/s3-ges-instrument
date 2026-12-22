#pragma once
#include <algorithm>
#include <cstdint>

namespace dashboard {
// The dial moves between measured positions only. Adapt its travel time to
// the observed PID cadence rather than adding a fixed 200 ms to a fast link.
struct Needle {
    int target=-1;
    float origin=0;
    uint32_t started=0,lastSample=0,interval=0,duration=200;

    int update(int input,uint32_t stamp,uint32_t now,bool reset=false){
        if(reset || input<0 || target<0){
            lastSample=stamp;
            interval=0;
            started=now;
            origin=target=input;
            return input;
        }
        if(stamp!=lastSample){
            uint32_t dt=stamp-lastSample;
            if(lastSample && stamp && dt<=600)
                interval=interval?(3*interval+dt+2)/4:dt;
            else interval=0;
            lastSample=stamp;
        }
        float t=std::min(1.f,float(now-started)/duration);
        float current=origin+(target-origin)*t;
        if(input!=target){
            origin=current;
            target=input;
            started=now;
            duration=interval?std::clamp<uint32_t>(interval*6/5,50,300):200;
        }
        return int(current+.5f);
    }
};
}
