#pragma once
#include <stdint.h>

namespace map_zoom {
constexpr uint8_t offline_max = 17;
constexpr uint8_t hot_native = 19;
// LVGL's inverse image transform multiplies a signed pixel offset by
// 65536. Keep the scaled tile (plus clipping margin) below 32768 px.
constexpr uint8_t render_max = hot_native + 6;
constexpr uint8_t limit(unsigned level, bool online) {
    const unsigned max = online ? render_max : offline_max;
    return level > max ? max : level;
}
constexpr uint8_t source(uint8_t level) {
    return level > hot_native ? hot_native : level;
}
constexpr int tile_span(uint8_t level) {
    return 256 << (level - source(level));
}
}
