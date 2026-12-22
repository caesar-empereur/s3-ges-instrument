#pragma once
#include <stdint.h>
#include <string.h>

enum class PageSlide { Left, Right, MenuUp, MenuForward, MenuBack };

// All coordinates are logical. Panel rotation is applied after composition.
inline int slide_distance(int elapsed_ms, int duration_ms) {
    if(elapsed_ms >= duration_ms) return 480;
    float t = float(elapsed_ms) / duration_ms;
    // Accelerate for the first fifth, cruise, then brake symmetrically.
    float remaining = 1 - t;
    float progress = t < .2f ? 3.125f*t*t :
                     t > .8f ? 1 - 3.125f*remaining*remaining : 1.25f*t - .125f;
    return 2 * int(240 * progress + 0.5f);
}

// CO5300 accepts even windows. Advance by one pixel pair even after a late
// wakeup, so the scan cannot catch a wide step at the moving boundary.
inline int reveal_next(int elapsed_ms, int previous) {
    int target=slide_distance(elapsed_ms,500);
    return target>previous ? previous+2 : previous;
}

// Reveal only the new columns. The old image stays in the panel's GRAM.
// One vertical band fits the same DMA buffer as a horizontal strip.
struct RevealBand {
    int x, width;
    RevealBand(PageSlide direction, int previous, int distance, int capacity) {
        width=distance-previous;
        if(width>capacity) width=capacity;
        x=direction==PageSlide::Left ? 480-previous-width : previous;
    }
    void copy(uint16_t *out, const uint16_t *target) const {
        for(int y=0;y<480;y++)
            memcpy(out+y*width,target+y*480+x,width*2);
    }
};

inline void menu_row(uint16_t *out, const uint16_t *from, const uint16_t *to,
                     int distance, int y) {
    const int edge=480-distance;
    memcpy(out, y<edge ? from+y*480 : to+(y-edge)*480,960);
}
