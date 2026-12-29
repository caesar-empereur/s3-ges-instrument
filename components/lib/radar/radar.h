#pragma once
#include <stdint.h>
#include <stddef.h>

namespace radar {
constexpr int page=15, capacity=24;
constexpr float radius=40.f;
enum class State { Offline, Clock, Locating, Fetching, Ready, Error, Limited };
struct Point { float lat,lon; };
struct Plane {
    char id[10];
    float east,north,track,knots,feet,age;
};
struct View {
    State state;
    bool gps;
    Point center;
    uint32_t stamp;
    int count;
    Plane planes[capacity];
};
bool valid(Point p);
bool locate(const char *json, Point &p);
bool parse(const char *json, View &v, double epoch);
void update(bool visible,bool fix,float lat,float lon);
void snapshot(View &out);
void draw(uint32_t now);
void release_canvas();
}
