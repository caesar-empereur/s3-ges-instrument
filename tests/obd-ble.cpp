#include "../components/lib/wireless/obd-ble.h"
#include <cassert>
#include <initializer_list>

int main(){
    using namespace obd_ble;
    const uint8_t exact[]={'O','B','D','I','I'};
    assert(allowed("OBDII"));
    assert(!allowed(nullptr));
    assert(classify(exact,sizeof exact,true)==Name::accepted);
    assert(classify(exact,sizeof exact,false)==Name::rejected);
    assert(classify(nullptr,0,false)==Name::absent);
    assert(classify(nullptr,5,true)==Name::rejected);
    const uint8_t embedded[]={'O','B','D','I','I',0,'X'};
    assert(classify(embedded,sizeof embedded,true)==Name::rejected);
    for(const char *s: {"","OBD","OBD2","obdii","OBDii","OBD II","OBDII "," OBDII",
                        "OBDII-Pro","ELM327","OBD\xE2\x85\xA1","OBDII-BLE"}){
        assert(!allowed(s));
        assert(classify(reinterpret_cast<const uint8_t*>(s),std::strlen(s),true)!=Name::accepted);
    }
    assert(!recent(1,0));
    assert(recent(2050,51));
    assert(!recent(2050,50));
    assert(recent(100,UINT32_MAX-50));
}
