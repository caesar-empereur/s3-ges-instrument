#pragma once
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cstdlib>

namespace obd {
enum Metric { Speed, Rpm, Coolant, Volts, Fuel, Rate, Lambda, Map, Baro, Codes, Count };
// Order matches the gear tiles at the end of dash.bin.
enum class Gear : uint8_t { unknown, park, reverse, neutral, d1, d2, d3, d4, d5, d6, d7, d8 };
inline Gear gear_code(unsigned code){
    if(code>=1 && code<=8) return Gear(unsigned(Gear::d1)+code-1);
    if(code==0x46) return Gear::park;
    if(code==0x3c) return Gear::reverse;
    if(code==0x32) return Gear::neutral;
    return Gear::unknown;
}
struct Sample {
    float value[Count]{};
    uint32_t stamp[Count]{};
    float trip=0, bootTrip=0, accel=NAN, brake=NAN;
    uint32_t driving=0, received=0;
    bool online=false;
    Gear gear=Gear::unknown;
    uint32_t gear_at=0;
    Gear current_gear(uint32_t now) const {
        return online && now-gear_at<=1500 ? gear : Gear::unknown;
    }
    float get(Metric i,uint32_t now) const {
        return online && stamp[i] && now-stamp[i] <= (i<=Rpm ? 3500u : 30000u) ? value[i] : NAN;
    }
};
Sample snapshot();

struct Vin {
    enum Status { offline, waiting, reading, ready, failed } status=offline;
    char text[18]{};
    // ELM auto-format: optional echo/length, then 0: 49 02 01 ... / 1: ... / 2: ...
    bool decode(const char *reply){
        char hex[41]{};
        size_t size=0;
        int part=0;
        for(const char *p=reply;*p;){
            if(*p==' ' || *p=='\r' || *p=='\n' || *p=='>'){ ++p; continue; }
            if(p[1]==':'){
                if(part>2 || *p!='0'+part || size!=(part==0?0u:part==1?12u:26u)) return false;
                ++part;
                p+=2;
            }
            size_t start=size;
            while(*p && *p!='\r' && *p!='\n' && *p!='>'){
                char c=*p++;
                if(c==' ') continue;
                if(size==40 || !strchr("0123456789ABCDEF",c)) return false;
                hex[size++]=c;
            }
            if(!start && !part && ((size==4 && !memcmp(hex,"0902",4)) ||
                                   (size==3 && !memcmp(hex,"014",3)))) size=0;
        }
        if(size!=40 || (part && part!=3) || memcmp(hex,"490201",6)) return false;
        char result[18]{};
        for(int i=0;i<17;i++){
            unsigned ch;
            if(sscanf(hex+6+i*2,"%2x",&ch)!=1 || !ch ||
               !strchr("0123456789ABCDEFGHJKLMNPRSTUVWXYZ",ch)) return false;
            result[i]=char(ch);
        }
        memcpy(text,result,sizeof text);
        return true;
    }
};
Vin vehicle_vin(bool request);

// Only commit complete, matching Mode 01 lines. ELM echoes and prompts may
// arrive in different BLE notifications, or several ECUs may reply together.
struct Decoder {
    Sample data;
    uint32_t accelerating=0, braking=0;
    void speed(float v,uint32_t now){
        const float old=data.get(Speed,now);
        uint32_t dt=now-data.stamp[Speed];
        if(!std::isfinite(old) || dt>2500){ accelerating=braking=0; return; }
        float km=(v+old)*dt/7200000.f;
        data.trip+=km;
        data.bootTrip+=km;
        if(v>0 && old>0) data.driving+=dt;
        if(old==0 && v>0) accelerating=data.stamp[Speed];
        if(v==0 || (accelerating && now-accelerating>120000)) accelerating=0;
        if(accelerating && v>=100){
            data.accel=(now-accelerating)/1000.f;
            accelerating=0;
        }
        if(old>=100 && v<100) braking=data.stamp[Speed];
        if(v>old || (braking && now-braking>60000)) braking=0;
        if(braking && v==0){ data.brake=(now-braking)/1000.f; braking=0; }
    }
    bool parse(const char *cmd,const char *reply,uint32_t now){
        if(!strcmp(cmd,"221E12")){
            data.gear=Gear::unknown;
            Gear value=Gear::unknown;
            for(const char *p=reply;*p;){
                char line[9]{};
                size_t n=0;
                while(*p && *p!='\r' && *p!='\n' && *p!='>'){
                    if(*p!=' '){
                        if(n==8) return false;
                        line[n++]=*p;
                    }
                    ++p;
                }
                if(*p) ++p;
                if(!n || !strcmp(line,cmd)) continue;
                if(n!=8 || strncmp(line,"621E12",6) || strspn(line,"0123456789ABCDEF")!=8) return false;
                Gear next=gear_code(strtoul(line+6,nullptr,16));
                if(next==Gear::unknown || (value!=Gear::unknown && next!=value)) return false;
                value=next;
            }
            if(value==Gear::unknown) return false;
            data.gear=value;
            data.gear_at=now;
            ++data.received;
            return true;
        }
        // One CAN payload: 41 0C rpmHi rpmLo 0D speed. Do not publish
        // a partial pair or mix fields from different responding ECUs.
        if(!strcmp(cmd,"010C0D") || !strcmp(cmd,"010C0D1")){
            char line[16]{};
            bool found=false;
            unsigned rpm=0,kmh=0;
            for(const char *p=reply;*p;){
                size_t n=0;
                while(*p && *p!='\r' && *p!='\n' && *p!='>'){
                    if(*p!=' '){
                        if(n>=sizeof(line)-1) return false;
                        line[n++]=*p;
                    }
                    ++p;
                }
                if(*p) ++p;
                line[n]=0;
                if(!n || !strcmp(line,cmd)) continue;
                if(found || n!=12 || strncmp(line,"410C",4) || strncmp(line+8,"0D",2) ||
                   strspn(line,"0123456789ABCDEF")!=n || sscanf(line+4,"%4x0D%2x",&rpm,&kmh)!=2)
                    return false;
                found=true;
            }
            // This XEL can report FF FC with the powertrain asleep.
            if(!found || rpm>=0xfffc) return false;
            speed(kmh,now);
            data.value[Speed]=kmh;
            data.value[Rpm]=rpm/4.f;
            data.stamp[Speed]=data.stamp[Rpm]=now;
            ++data.received;
            return true;
        }
        for(const char *p=reply; *p; ){
            char s[96]={};
            size_t n=0;
            while(*p && *p!='\r' && *p!='\n' && *p!='>'){
                if(*p!=' ' && n<sizeof(s)-1) s[n++]=*p;
                ++p;
            }
            if(*p) ++p;
            Metric m;
            float v;
            if(!strcmp(cmd,"ATRV")){
                char *end;
                v=strtof(s,&end);
                if(end==s || strcmp(end,"V") || !(v>=0 && v<=60)) continue;
                m=Volts;
            }else{
                if(n<6 || strncmp(s,"41",2) || strncmp(s+2,cmd+2,2) ||
                   strspn(s,"0123456789ABCDEF")!=n || n%2) continue;
                unsigned pid,a,b=0;
                int bytes=sscanf(s+2,"%2x%2x%2x",&pid,&a,&b);
                if(bytes<2 || ((pid==12 || pid==0x44 || pid==0x5e) && bytes<3)) continue;
                unsigned ab=256*a+b;
                switch(pid){
                    case 0x0D:m=Speed;v=a;speed(v,now);break;
                    case 0x0C:
                        if(ab>=0xfffc) continue;
                        m=Rpm;v=ab/4.f;break;
                    case 0x05:m=Coolant;v=(int)a-40;break;
                    case 0x2F:m=Fuel;v=a*100.f/255;break;
                    case 0x5E:m=Rate;v=ab*.05f;break;
                    case 0x44:m=Lambda;v=ab/32768.f;break;
                    case 0x0B:m=Map;v=a;break;
                    case 0x33:m=Baro;v=a;break;
                    case 0x01:if(n<12)continue;m=Codes;v=a&127;break;
                    default:continue;
                }
            }
            data.value[m]=v;
            data.stamp[m]=now;
            ++data.received;
            return true;
        }
        return false;
    }
};
}
