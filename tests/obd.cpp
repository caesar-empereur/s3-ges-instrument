#include "../components/lib/speed/obd.h"
#include "../components/lib/wireless/elm-poll.h"
#include "../components/lib/wireless/elm-trace.h"
#include <cassert>
#include <initializer_list>
int main(){
    using namespace obd;
    Trace trace;
    trace.connect("OBDII", 10);
    trace.record("ATI","ATI\rELM327 v1.5\r>",false,20);
    trace.record("ATDP","ISO 15765-4 (CAN 11/500)\r>",false,30);
    trace.record("ATRV","12.5V\r>",true,40);
    assert(!elm_ecu_live(&trace.link,40));
    assert(!strcmp(trace.link.version,"ELM327 v1.5"));
    assert(!strcmp(trace.link.protocol,"ISO 15765-4 (CAN 11/500)"));
    trace.record("010C0D1","010C0D1\r41 0C 14 4C 0D 51 \r\r>",true,100);
    assert(elm_ecu_live(&trace.link,3600) && !elm_ecu_live(&trace.link,3601));
    auto frozen=trace.history;
    for(int i=0;i<60;i++) trace.record("0105","NO DATA\r>",false,200+i);
    trace.record("010D","41 0D 01\r41 0D 02\r>",true,300);
    assert(!strcmp(elm_history_at(&frozen,4)->reply,"41 0C 14 4C 0D 51"));
    assert(!strcmp(elm_history_at(&trace.history,0)->reply,"NO DATA"));
    assert(!strcmp(elm_history_at(&trace.history,47)->reply,"41 0D 02"));
    assert(!elm_history_at(&trace.history,48));
    trace.disconnect();
    assert(!elm_ecu_live(&trace.link,301));
    trace.connect("new",310);
    assert(trace.link.session==2 && !trace.link.protocol[0] && !trace.history.count);
    PollPlan plan;
    assert(!strcmp(plan.next(50),"010D"));
    plan.complete("010D",true,"410D32",100);
    assert(!strcmp(plan.next(101),"ATDP"));
    plan.complete("ATDP",false,"ATDP\rISO 15765-4 (CAN 11/500)\r",120);
    assert(!strcmp(plan.next(121),"010C0D"));
    Decoder pair;
    pair.data.online=true;
    const char *raw="010C0D\r41 0C 14 4C 0D 51 \r\r>";
    assert(pair.parse("010C0D",raw,200));
    assert(pair.data.get(Speed,200)==81 && pair.data.get(Rpm,200)==1299);
    plan.complete("010C0D",true,raw,200);
    assert(!strcmp(plan.next(201),"010C0D1"));
    assert(pair.parse("010C0D1","010C0D1\r410C14390D50\r>",250));
    assert(pair.data.get(Speed,250)==80 && pair.data.get(Rpm,250)==1294.25f);
    assert(pair.data.trip>0 && pair.data.driving==50);
    assert(!pair.parse("010C0D","410C01000D02\r410C02000D03\r",270));
    assert(!pair.parse("010C0D","410C1234\r",270));
    assert(!pair.parse("010C0D","410C00000500",270));
    assert(!pair.parse("010C0D1","NO DATA\r>",270));
    assert(pair.data.stamp[Speed]==250 && pair.data.stamp[Rpm]==250);
    assert(!strcmp(plan.next(650),"0105"));
    plan.complete("0105",false,"NO DATA",670);
    assert(!strcmp(plan.next(671),"221E12"));
    plan.complete("221E12",true,"621E1201",672);
    assert(!strcmp(plan.next(673),"010C0D1"));
    plan.complete("010C0D1",false,"?",680);
    assert(!strcmp(plan.next(681),"010C0D"));
    plan.complete("010C0D",false,nullptr,800);
    assert(!strcmp(plan.next(801),"010D") && !strcmp(plan.next(802),"010C"));
    plan={};
    plan.complete("010D",true,"410D00",10);
    plan.complete("ATDP",false,"ISO 9141-2",30);
    assert(plan.mode==PollPlan::single);
    assert(!strcmp(plan.next(100),"010D") && !strcmp(plan.next(200),"010C"));
    assert(!strcmp(plan.next(300),"221E12"));
    plan.complete("221E12",false,"NO DATA",320);
    assert(!plan.gearRetryMs());
    plan.complete("221E12",false,nullptr,700);
    assert(!plan.gearRetryMs());
    plan.complete("221E12",false,"NO DATA",1100);
    assert(plan.gearRetryMs()==15000);
    for(int t=1200;t<16100;t+=100) assert(strcmp(plan.next(t),"221E12"));
    for(auto mode:{PollPlan::single,PollPlan::paired,PollPlan::fast}){
        PollPlan p;
        p.mode=mode;
        uint32_t now=0xfffffc00u; // cross the uint32_t clock wrap
        auto waitGear=[&](){
            for(unsigned elapsed=110;elapsed<=3000;elapsed+=110){
                now+=110;
                if(!strcmp(p.next(now),"221E12")) return elapsed;
            }
            return 0u;
        };
        assert(waitGear());
        p.complete("221E12",true,"621E1202",now);
        for(unsigned miss=1;miss<=4;++miss){
            auto dt=waitGear();
            assert(dt && (miss<=3 ? dt<1000 : dt>=1500));
            p.complete("221E12",false,miss==2?nullptr:"NO DATA",now);
            p.complete("010D",true,"410D01",now);
            assert(p.gearRetryMs()==(miss>=3?1500u:0u));
        }
        assert(waitGear()>=1500);
        p.complete("221E12",true,"621E1203",now);
        assert(!p.gearMisses && !p.gearRetryMs());
        auto dt=waitGear();
        assert(dt && dt<1000);
        p={};
        assert(!p.gearSupported && !p.gearMisses);
    }
    Decoder box;
    box.data.online=true;
    assert(box.parse("221E12","221E12\r62 1E 12 46\r>",100));
    assert(box.data.current_gear(101)==Gear::park);
    assert(box.data.current_gear(1601)==Gear::unknown);
    assert(gear_code(50)==Gear::neutral && gear_code(60)==Gear::reverse);
    for(unsigned i=1;i<=8;i++){
        char response[16];
        snprintf(response,sizeof response,"621E12%02X",i);
        assert(box.parse("221E12",response,200));
        assert(box.data.current_gear(210)==Gear(unsigned(Gear::d1)+i-1));
    }
    for(auto bad:{"NO DATA","621E1200","621E1209","621E120","621E1F01","621E1201\r621E1202"}){
        assert(!box.parse("221E12",bad,250));
        assert(box.data.current_gear(251)==Gear::unknown);
    }
    Decoder d;
    d.data.online=true;
    assert(!d.parse("010C","41 0C FF FC",10));
    assert(!d.parse("010C0D","410CFFFC0D00",20));
    assert(std::isnan(d.data.get(Rpm,30)));
    assert(d.parse("010C","410CFFFC\r410C0AA0",40) && d.data.get(Rpm,40)==680);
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
    Vin vin;
    assert(vin.decode("0902\r014\r0: 49 02 01 31 4D 38\r1: 47 44 4D 39 41 58 4B\r2: 50 30 34 32 37 38 38\r>"));
    assert(!strcmp(vin.text,"1M8GDM9AXKP042788"));
    assert(vin.decode("490201314D3847444D3941584B50303432373838"));
    assert(!vin.decode("NO DATA"));
    assert(!vin.decode("0: 49 02 01 31 4D 38\r2: 50 30 34 32 37 38 38"));
    assert(!vin.decode("490201314D3847444D3941584B50303432373849"));
    assert(d.parse("010B","410B9C",4000));
    assert(d.parse("0133","413365",4000));
    assert(d.data.value[Map]-d.data.value[Baro]==55);
    d.data.online=false;
    assert(std::isnan(d.data.get(Map,4001)));
}
