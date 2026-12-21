#include "../components/lib/gps/nmea.h"
#include "../components/lib/gps/coordinate-display.h"
#include <cassert>

static bool send(Nmea& rx,const char *body,uint32_t now){
    char line[160];
    unsigned sum=0;
    for(const char *p=body;*p;p++) sum^=*p;
    snprintf(line,sizeof line,"$%s*%02X",body,sum);
    return rx.parse(line,now);
}

int main(){
    Nmea rx;
    char damaged[]="$GPRMC,020304,A,3112.0,N,12130.0,E,12,90,120424*FF";
    assert(!rx.parse(damaged,100));
    assert(!rx.read(100).fix_valid);
    assert(send(rx,"GNRMC,080900,V,,,,,,,010124,,,N",500));
    assert(!rx.read(500).fix_valid);
    assert(send(rx,"GPGSV,3,1,12",600));
    assert(send(rx,"BDGSV,2,1,08",600));
    assert(send(rx,"GBGSV,3,1,11",601));
    assert(send(rx,"GNGGA,160101,3112.0,N,12130.0,E,1,09,0.9,25.6,M,1,M,,",700));
    const char *rmc="GNRMC,160101.00,A,3112.0,N,12130.0,E,10.0,91.3,280224,,,A";
    assert(send(rx,rmc,750));
    auto d=rx.read(800);
    assert(d.fix_valid && d.altitude_valid && d.heading_valid && d.velocity_valid);
    assert(!strcmp(d.utc_time,"2024-02-29 00:01:01"));
    assert(fabs(d.latitude-31.2)<1e-5 && d.longitude==121.5);
    CoordinateDisplay east(d.longitude,false,true),north(d.latitude,true,true);
    assert(!strcmp(east.degrees,"E 121°") && !strcmp(east.minutes,"30' 00.0\""));
    assert(!strcmp(north.degrees,"N 31°") && !strcmp(north.minutes,"12' 00.0\""));
    CoordinateDisplay carry(12.999999f,false,true),missing(0,true,false),edge(-90,true,true);
    assert(!strcmp(carry.degrees,"E 13°") && !strcmp(carry.minutes,"00' 00.0\""));
    assert(!strcmp(missing.degrees,"--°") && !strcmp(edge.degrees,"S 90°"));
    assert(d.speed==19 && d.speed_kont==10 && d.altitude==26 && d.altitude_feet==84);
    assert(rx.used_count(800)==9 && d.gps_sat_num==12 && d.beidou_sat_num==11);
    assert(send(rx,"GNVTG,123.4,T,,M,10.8,N,20.0,K,A",1000));
    assert(rx.read(1000).speed==20 && rx.read(1000).heading==123);
    assert(send(rx,rmc,3300));
    assert(!rx.read(3300).fix_valid && !rx.read(3300).speed_valid);
    assert(!rx.read(14000).gps_sat_num && !rx.read(14000).beidou_sat_num);
    assert(send(rx,"GPRMC,233001,A,1200.0,S,07700.0,W,0,,311225,,,A",15000));
    d=rx.read(15000);
    assert(d.fix_valid && !d.heading_valid && d.speed_valid && !d.altitude_valid);
    assert(d.latitude==-12 && d.longitude==-77 && !strcmp(d.utc_time,"2026-01-01 07:30:01"));
    assert(!strcmp(CoordinateDisplay(d.longitude,false,true).degrees,"W 77°"));
    assert(!strcmp(CoordinateDisplay(d.latitude,true,true).degrees,"S 12°"));
    assert(send(rx,"GNRMC,003001,A,1261.0,N,07700.0,E,0,0,010126",16000));
    assert(!rx.read(16000).fix_valid);
}
