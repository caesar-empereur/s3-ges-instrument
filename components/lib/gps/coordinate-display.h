#pragma once
#include <cmath>
#include <cstdio>

struct CoordinateDisplay {
    char degrees[16] = "--°";
    char minutes[20] = "--' --.-\"";

    CoordinateDisplay(float value, bool latitude, bool valid) {
        if(!valid || !std::isfinite(value) || std::fabs(value)>(latitude?90:180)) return;
        // Round once before splitting so 59.95 seconds carries into the next minute.
        int tenths=int(std::lround(std::fabs(double(value))*36000));
        char direction=(latitude?"NS":"EW")[std::signbit(value)?1:0];
        std::snprintf(degrees,sizeof degrees,"%c %d°",direction,tenths/36000);
        std::snprintf(minutes,sizeof minutes,"%02d' %02d.%d\"",tenths/600%60,tenths/10%60,tenths%10);
    }
};
