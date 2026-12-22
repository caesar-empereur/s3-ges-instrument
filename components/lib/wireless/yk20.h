#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace yk20 {
// Public address in NimBLE byte order. Only this instrument's remote is used.
constexpr uint8_t address[] = {0x63,0x24,0x3b,0x24,0x7a,0xe7};

class Filter {
    // The remote repeats the same event for about a second. Remember recent
    // counters even if a late copy arrives after the next press.
    struct Recent { uint8_t counter; uint32_t time; };
    Recent recent[8]{};
    unsigned used=0, next=0;
public:
    bool accept(const uint8_t *peer, const uint8_t *data, size_t size, uint32_t now) {
        // Observed MiBeacon event envelope, excluding idle/name advertisements.
        // The payload is opaque. This is a page shortcut, not authentication.
        constexpr uint8_t prefix[]={0x02,0x01,0x06,0x18,0x16,0x95,0xfe,0x58,0x59,0x76,0x8d};
        if(size!=28 || memcmp(peer,address,6) || memcmp(data,prefix,sizeof prefix)
           || memcmp(data+12,address,6)) return false;
        for(unsigned i=0;i<used;i++)
            if(recent[i].counter==data[11] && now-recent[i].time<10000) return false;
        recent[next]={data[11],now};
        next=(next+1)%8;
        if(used<8) ++used;
        return true;
    }
};
}
