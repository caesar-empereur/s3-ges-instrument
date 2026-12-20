#include "../components/lib/speed/obd.h"
#include <cassert>
int main(){
    using namespace obd;
    Decoder d;
    d.data.online=true;
    assert(!d.parse("010D","NO DATA\r>",50));
    assert(!d.parse("010C","410C40\r",60));
    assert(!d.parse("010D","410C4072",70));
    assert(d.parse("010C","010C\r41 0C 40 72\r>",80));
    assert(d.data.get(Rpm,100)==4124.5f);
    assert(std::isnan(d.data.get(Rpm,4000)));
    assert(d.parse("0105","41 05 00",90) && d.data.value[Coolant]==-40);
    assert(d.parse("ATRV","ATRV\r14.6V\r>",95) && d.data.value[Volts]==14.6f);
    assert(d.parse("010D","410D00",100));
    assert(d.parse("010D","410D32",1100));
    assert(d.parse("010D","410D64",2100));
    assert(d.data.accel==2 && d.data.driving==1000);
    assert(d.parse("010D","410D00",3100));
    assert(d.data.brake==1 && fabs(d.data.trip-150.f/3600)<.0001);
    assert(d.data.bootTrip==d.data.trip);
    assert(d.parse("015E","415E0098",4000) && fabs(d.data.value[Rate]-7.6f)<.001);
    assert(d.parse("0144","41448000",4000) && d.data.value[Lambda]==1);
    assert(d.parse("0101","410182000000",4000) && d.data.value[Codes]==2);
    assert(!d.parse("0101","4101FF",4000));
    assert(d.parse("012F","412FCC",4000) && d.data.value[Fuel]==80);
    assert(d.parse("015C","415C8A",4000) && d.data.value[Oil]==98);
    assert(d.parse("010B","410B9C",4000));
    assert(d.parse("0133","413365",4000));
    assert(d.data.value[Map]-d.data.value[Baro]==55);
    d.data.online=false;
    assert(std::isnan(d.data.get(Map,4001)));
}
