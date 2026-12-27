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
    // Simulator D4: stale 11/500 selection, then successful auto detection.
    Decoder bench;
    bench.data.online=true;
    assert(!bench.parse("010D","010D\rCAN ERROR\r\r>",1));
    assert(bench.parse("010D","010D\r41 0D B5 \r\r>",2));
    assert(bench.parse("010C","010C\r41 0C 1B EE \r\r>",3));
    assert(bench.data.get(Speed,3)==181 && bench.data.get(Rpm,3)==1787.5f);
    // D5 and D6, 29-bit CAN with headers suppressed.
    assert(bench.parse("010C0D","010C0D\r41 0C 1B E4 0D 95 \r\r>",4));
    assert(bench.parse("010C0D1","010C0D1\r41 0C 1B EE 0D 94 \r\r>",5));
    assert(bench.data.get(Speed,5)==148 && bench.data.get(Rpm,5)==1787.5f);
    // D7, D8 and D9 use single PID reads.
    assert(bench.parse("010C","010C\r41 0C 1C 01 \r\r>",6));
    assert(bench.data.get(Rpm,6)==1792.25f);
    assert(bench.parse("010D","010D\r41 0D 9F \r\r>",7));
    assert(bench.parse("010C","010C\r41 0C 1D C3 \r\r>",8));
    assert(bench.data.get(Speed,8)==159 && bench.data.get(Rpm,8)==1904.75f);
    assert(bench.parse("010D","010D\r41 0D A0 \r\r>",9));
    assert(bench.parse("010C","010C\r41 0C 1D CC \r\r>",10));
    assert(bench.data.get(Speed,10)==160 && bench.data.get(Rpm,10)==1907);
    PollPlan plan;
    auto init=[](PollPlan &p){
        if(p.mode==PollPlan::identify){
            assert(!strcmp(p.next(0),"ATI"));
            p.complete("ATI",false,"ELM327 v1.5",1);
        }
        for(auto cmd:{"ATPC","ATH0","ATSP0"}){
            assert(!strcmp(p.next(2),cmd));
            p.complete(cmd,false,"OK",3);
        }
        assert(!strcmp(p.next(4),"0100") && p.timeout()>=20000);
    };
    for(auto protocol:{"ISO 15765-4 (CAN 11/500)","AUTO, ISO 15765-4 (CAN 11/250)",
                       "ISO 15765-4 (CAN 29/500)","ISO 15765-4 (CAN 29/250)"}){
        PollPlan p;
        init(p);
        p.complete("0100",false,"SEARCHING...\r41 00 BE 3E B8 13",10);
        assert(!strcmp(p.next(11),"010D"));
        p.complete("010D",true,"410D32",12);
        assert(!strcmp(p.next(13),"ATDP"));
        p.complete("ATDP",false,protocol,14);
        assert(p.mode==PollPlan::probe);
        p.complete("010C0D",false,"NO DATA",15);
        assert(p.mode==PollPlan::single);
        for(int i=0;i<3;i++){
            p.complete("221E12",false,"NO DATA",16);
            p.complete("010D",false,"CAN ERROR",17);
        }
        assert(p.mode==PollPlan::closeBus && p.delayMs==3000);
        init(p);
        p.complete("0100",false,"UNABLE TO CONNECT",18);
        assert(p.delayMs==10000);
        init(p);
        p.complete("0100",false,nullptr,19);
        assert(p.delayMs==30000);
        init(p);
        p.complete("0100",false,"NO DATA",20);
        p.complete("010D",false,"NO DATA",21);
        p.complete("010C",true,"410C1234",22);
        assert(!strcmp(p.next(23),"ATDP") && !p.retries);
    }
    for(auto protocol:{"AUTO, ISO 9141-2","AUTO, ISO 14230-4 (KWP 5BAUD)","AUTO, ISO 14230-4 (KWP FAST)"}){
        PollPlan p;
        init(p);
        p.complete("0100",false,"SEARCHING...\r41 00 FF FF FF FF",5600);
        p.complete("010D",true,"410D95",6000);
        p.complete("ATDP",false,protocol,6100);
        assert(p.mode==PollPlan::single && !strcmp(p.next(6200),"010D"));
        for(unsigned i=0;i<12;i++){
            p.complete("010D",false,"NO DATA",6300);
            p.complete("010C",true,"410C1234",6400);
            assert(p.mode==PollPlan::single && !p.missing);
        }
        for(unsigned i=0;i<8;i++){
            p.complete("ATRV",true,"12.4V",6500);
            p.complete("221E12",false,"NO DATA",6600);
            p.complete("0105",false,"NO DATA",6700);
            assert(p.mode==PollPlan::single);
            p.complete(i%2?"010C":"010D",false,"010D\rNO DATA\r\r>",6800);
        }
        assert(p.mode==PollPlan::closeBus && p.delayMs==3000);
        init(p);
        p.complete("0100",false,"NO DATA",6900);
        for(int i=0;i<8;i++) p.complete(i%2?"010C":"010D",false,"NODATA",7000);
        assert(p.mode==PollPlan::closeBus && p.delayMs==10000);
    }
    init(plan);
    plan.complete("0100",false,"4100BE3EB813",40);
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
    init(plan);
    plan.complete("0100",false,"4100BE3EB813",5);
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
        p.protocolKnown=true;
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
