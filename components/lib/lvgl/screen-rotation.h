#pragma once
#include <stdint.h>
namespace screen {
struct Point { int32_t x,y; };
// Inverse of the clockwise panel transform. A displacement has no origin.
constexpr Point to_ui(int32_t x,int32_t y,unsigned turns,int32_t edge=479) {
    switch(turns & 3u){
        case 1: return {y,edge-x};
        case 2: return {edge-x,edge-y};
        case 3: return {edge-y,x};
        default: return {x,y};
    }
}
}
