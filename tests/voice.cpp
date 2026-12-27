#include "../components/lib/audio/alert-policy.h"
#include "../components/lib/audio/voice-decode.h"
#include <cassert>
#include <cstdio>

int main(){
    auto flight=[](float p,float r){return angle_alert(false,p,r,45,45);};
    auto car=[](float p,float r){return angle_alert(true,p,r,20,20);};
    assert(!flight(45,0).id && !flight(NAN,150).id);
    assert(flight(-50,0).id==VOICE_PULL && flight(50,0).id==VOICE_NOSE);
    assert(flight(0,-55).id==VOICE_BANK && flight(0,55).id==VOICE_BANK);
    assert(flight(0,170).id==VOICE_INVERT && flight(0,-170).level==4);
    assert(flight(-85,150).id==VOICE_PULL);
    for(int i=1;i<VOICE_COUNT;++i){
        auto id=static_cast<voice_id_t>(i);
        bool flight_warning=id==VOICE_PULL || id==VOICE_NOSE || id==VOICE_BANK || id==VOICE_INVERT;
        assert(voice_uses_english(id,false)==flight_warning);
        assert(voice_uses_english(id,true));
    }
    assert(car(22,0).id==VOICE_UPHILL && car(-22,0).id==VOICE_DOWNHILL);
    assert(car(31,0).id==VOICE_PITCH && car(0,-170).id==VOICE_TILT);
    drive_range_t speed={120,200},rpm={3000,7000};
    assert(!drive_alert(NAN,NAN,speed,rpm,false).id);
    assert(!drive_alert(150,8200,{0,200},{0,7000},false).id);
    assert(!drive_alert(119.9f,2999,speed,rpm,false).id);
    assert(drive_alert(140,3000,speed,rpm,true).id==VOICE_SPEED);
    assert(drive_alert(120,3000,speed,rpm,true).id==VOICE_RPM);
    assert(drive_alert(120,3000,speed,rpm,false).id==VOICE_SPEED);
    unsigned prior=1000;
    for(unsigned i=0;i<5;i++){
        auto s=drive_alert(120+20*i,0,speed,rpm,false);
        auto r=drive_alert(0,3000+1000*i,speed,rpm,true);
        assert(s.level==i+1 && r.level==s.level);
        assert(s.period_ms<prior && r.period_ms==s.period_ms);
        assert(drive_alert(139+20*i,0,speed,rpm,false).level==s.level);
        assert(drive_alert(0,3999+1000*i,speed,rpm,false).level==r.level);
        prior=s.period_ms;
    }
    assert(prior==90 && pulse_duration(90)==50);
    assert(drive_alert(245,0,speed,rpm,false).period_ms==90);
    assert(drive_alert(0,8000,speed,rpm,false).period_ms==90);
    assert(drive_alert(170,0,{125,170},rpm,false).period_ms==90);
    assert(drive_alert(169,0,{125,170},rpm,false).period_ms>90);
    assert(drive_alert(160,4000,{120,240},{3000,4000},false).id==VOICE_RPM);
    for(int mode=0;mode<2;++mode){
        int limit=mode?20:45;
        int span=mode?20:40;
        unsigned prev=900;
        for(int i=1;i<=span*10;i++){
            float angle=limit+i*.1f;
            auto a=angle_alert(mode,angle,0,limit,limit);
            unsigned period=a.period_ms;
            assert(period<=prev && period>=90 && period%10==0);
            assert(period==angle_alert(mode,0,-angle,limit,limit).period_ms);
            assert(period==angle_alert(mode,-angle,angle*.5f,limit,limit).period_ms);
            assert(period==angle_alert(mode,0,angle,limit,limit).period_ms);
            assert(pulse_duration(period)+30<=period);
            prev=period;
        }
        assert(prev==90);
    }
    assert(flight(0,-170).period_ms==70 && pulse_duration(70)==40);
    assert(car(25,0).period_ms==420);
    assert(flight(-65,0).period_ms==230);
    FILE *f=fopen("components/lib/audio/voices.bin","rb");
    assert(f);
    unsigned char data[18000];
    for(int i=0;i<(VOICE_COUNT-1)*2;i++){
        int lo=fgetc(f),hi=fgetc(f);
        unsigned n=lo+256*hi;
        assert(n>600 && n<sizeof(data) && fread(data,1,n,f)==n);
        voice_reader_t r{data,0,n*2,0,0};
        int peak=0;
        while(r.n<r.length){
            int16_t mono[160];
            voice_frame(&r,mono);
            for(int s:mono) if(s>peak) peak=s;
        }
        assert(peak>1200);
    }
    assert(fgetc(f)==EOF);
    fclose(f);
    puts("PASS: alert policy, 38 embedded clips");
}
