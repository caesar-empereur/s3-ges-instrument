#include "../components/lib/gps/elevation-history.h"
#include <cassert>

int main(){
    elevation::History h;
    gps_data_t g{};
    const uint32_t start=0xfffff000u;
    h.update(g,start);
    assert(!h.size);
    g.fix_valid=g.altitude_valid=true;
    g.altitude=-15;
    strcpy(g.utc_time,"2026-12-28 23:40:30");
    h.update(g,start);
    assert(h.size==1 && h.samples[0]==-15);
    char time[6];
    h.tickLabel(1,time);
    assert(!strcmp(time,"00:10"));
    h.update(g,start+29999);
    assert(h.size==1);
    g.altitude_valid=false;
    h.update(g,start+30000);
    g.altitude_valid=true;
    h.update(g,start+90000);
    assert(h.size==4 && h.samples[1]==h.missing && h.samples[2]==h.missing && h.samples[3]==-15);
    for(int i=4;i<=122;++i){
        g.altitude=i;
        h.update(g,start+i*30000u);
    }
    assert(h.size==121 && h.samples[0]==h.missing && h.samples[1]==-15 && h.samples[120]==122);
    h.tickLabel(0,time);
    assert(!strcmp(time,"23:41"));
    h.tickLabel(2,time);
    assert(!strcmp(time,"00:41"));
    g.fix_valid=false;
    h.update(g,start+300*30000u);
    for(auto n:h.samples) assert(n==h.missing);
}
