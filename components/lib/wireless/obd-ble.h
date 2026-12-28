#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace obd_ble {
constexpr char name[]="OBDII"; // Two ASCII capital I characters.

inline bool allowed(const char *label){
    return label && std::strcmp(label,name)==0;
}

// AD data is length-delimited, not a C string. A shortened local name or
// "OBDII\0..." must never become a match by truncation.
enum class Name { absent, rejected, accepted };
inline Name classify(const uint8_t *data,std::size_t length,bool complete){
    if(!length) return Name::absent;
    return complete && data && length==sizeof(name)-1 &&
           std::memcmp(data,name,length)==0 ? Name::accepted : Name::rejected;
}

inline bool recent(uint32_t now,uint32_t seen){
    return seen && uint32_t(now-seen)<2000;
}
}
