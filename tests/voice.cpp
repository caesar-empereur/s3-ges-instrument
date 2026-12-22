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
    assert(car(22,0).id==VOICE_UPHILL && car(-22,0).id==VOICE_DOWNHILL);
    assert(car(31,0).id==VOICE_PITCH && car(0,-170).id==VOICE_TILT);
    assert(!drive_alert(NAN,NAN,120,7000,false).id);
    assert(!drive_alert(150,8200,0,0,false).id);
    assert(drive_alert(120,0,120,7000,false).level==1);
    assert(drive_alert(130,0,120,7000,false).level==2);
    assert(drive_alert(140,7000,120,7000,true).id==VOICE_SPEED);
    assert(drive_alert(120,7000,120,7000,true).id==VOICE_RPM);
    assert(drive_alert(0,7500,120,7000,false).level==2);
    assert(drive_alert(0,8000,120,7000,false).level==3);
    auto speed=drive_alert(120,0,120,7000,false);
    assert(alert_period(speed,0)==850 && alert_period(speed,3500)==500);
    assert(alert_period(speed,7000)==280 && pulse_duration(280)==80);
    for(int mode=0;mode<2;++mode){
        int limit=mode?20:45;
        int span=mode?20:40;
        unsigned prev=900;
        for(int i=1;i<=span*10;i++){
            float angle=limit+i*.1f;
            auto a=angle_alert(mode,angle,0,limit,limit);
            unsigned period=alert_period(a,0);
            assert(period<=prev && period>=90 && period%10==0);
            assert(period==alert_period(a,15000));
            assert(period==alert_period(angle_alert(mode,0,-angle,limit,limit),0));
            assert(period==alert_period(angle_alert(mode,-angle,angle*.5f,limit,limit),0));
            assert(period==alert_period(angle_alert(mode,0,angle,limit,limit),0));
            assert(pulse_duration(period)+30<=period);
            prev=period;
        }
        assert(prev==90);
    }
    assert(alert_period(flight(0,-170),0)==70 && pulse_duration(70)==40);
    assert(alert_period(car(25,0),0)==420);
    assert(alert_period(flight(-65,0),0)==230);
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
