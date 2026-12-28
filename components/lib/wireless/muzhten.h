#pragma once
#include "../button/button-input.h"

namespace muzhten {
constexpr bool matches(const uint8_t *data,unsigned length,bool complete) {
    constexpr char name[]="MUZHTEN";
    if(!complete || !data || length!=sizeof(name)-1) return false;
    for(unsigned i=0;i<length;++i) if(data[i]!=name[i]) return false;
    return true;
}
enum class Key : uint8_t { none, up, down, center, reset };
Key take();

// Report 1 emulates a finger. Consume a complete stroke exactly once.
struct Decoder {
    bool touching=false;
    int x=0,y=0,lastY=0;
    uint32_t start=0;
    bool vertical=false,center=false;
    constexpr Key feed(const uint8_t *p,uint32_t now) {
        int px=p[1] | ((p[2]&15)<<8), py=(p[2]>>4) | (p[3]<<4);
        if(touching && now-start>=600) touching=false;
        if(p[0]==3) {
            if(!touching) {
                touching=true;
                start=now;
                x=px;
                y=py;
                vertical=center=true;
            }
            vertical=vertical && px>=260 && px<=340 && px-x>=-50 && px-x<=50;
            center=center && px>=290 && px<=310 && py>=446 && py<=466;
            lastY=py;
        } else if(touching) {
            touching=false;
            if(p[0]!=0 && p[0]!=2) return Key::none;
            if(vertical && lastY-y>=300) return Key::up;
            if(vertical && y-lastY>=300) return Key::down;
            if(center && px>=290 && px<=310 && py>=446 && py<=466) return Key::center;
        }
        return Key::none;
    }
};

// Separate contacts prevent a physical click and a remote click forming a double.
struct Buttons {
    board_keys::Power power;
    uint32_t pressed=0;
    bool pulse=false;
    constexpr board_keys::Action sample(Key k,uint32_t now) {
        using board_keys::Action;
        if(k==Key::reset) { *this={}; return Action::none; }
        if(k==Key::center) { pressed=now; pulse=true; }
        if(now-pressed>=45) pulse=false;
        if(k==Key::up) return Action::left;
        if(k==Key::down) return Action::right;
        return power.sample(pulse,now);
    }
};
}
