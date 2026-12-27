#pragma once
#include <cstdint>
#include <cstring>

namespace obd {
struct PollPlan {
    enum Mode { identify, closeBus, headers, automatic, search, start, protocol, probe, fast, paired, single } mode=identify;
    unsigned errors=0, retries=0, delayMs=1, missing=0;
    bool protocolKnown=false;
    bool polling() const {return mode==fast || mode==paired || mode==single;}
    unsigned timeout() const {
        if(mode==search || mode==start) return 30000;
        return 2500;
    }
    void restart(){
        unsigned count=retries<3?retries+1:3;
        *this=PollPlan{};
        mode=closeBus;
        retries=count;
        delayMs=count==1?3000:count==2?10000:30000;
    }
    unsigned phase=0,slow=0;
    uint32_t lastAux=0,lastGear=0;
    bool gearSupported=false;
    unsigned gearMisses=0;
    uint32_t gearRetryMs() const {
        if(gearMisses<3) return 0;
        // A previously responsive gearbox may be between shifts. Probe unknown
        // vehicles less often so unsupported queries don't dominate the link.
        return gearSupported ? 1500u : 15000u;
    }
    bool combined() const {return mode==probe || mode==fast || mode==paired;}
    const char *next(uint32_t now){
        static const char *const auxiliary[]={"0105","ATRV","012F","015E","0144","010B","0133","0101"};
        if(mode==identify) return "ATI";
        if(mode==closeBus) return "ATPC";
        if(mode==headers) return "ATH0";
        if(mode==automatic) return "ATSP0";
        if(mode==search) return "0100";
        if(mode==protocol) return "ATDP";
        if(mode==start) return "010D";
        if(mode==probe) return "010C0D";
        bool gearEnabled=now-lastGear>=gearRetryMs();
        if(mode==single){
            // Keep speed/RPM pairs intact. Give the other PIDs one slot in seven.
            unsigned slot=phase++%(gearEnabled?7:5);
            if(gearEnabled && (slot==2 || slot==6)){
                lastGear=now;
                return "221E12";
            }
            if(!gearEnabled && slot!=4) return slot%2?"010C":"010D";
            if(gearEnabled && slot!=5) return slot==0 || slot==3?"010D":"010C";
        }else if(now-lastAux<450){
            if(gearEnabled && now-lastGear>=350){
                lastGear=now;
                return "221E12";
            }
            return mode==fast?"010C0D1":"010C0D";
        }
        lastAux=now;
        return auxiliary[slow++%(sizeof auxiliary/sizeof auxiliary[0])];
    }
    void complete(const char *cmd,bool valid,const char *reply,uint32_t now){
        delayMs=1;
        if(mode==identify){mode=closeBus;return;}
        if(mode==closeBus){mode=headers;return;}
        if(mode==headers){mode=automatic;return;}
        if(mode==automatic){mode=search;return;}
        // A supported-PID query starts ELM discovery. Never count it as speed.
        if(mode==search){
            if(!reply || strstr(reply,"CAN ERROR") || strstr(reply,"UNABLE TO CONNECT")){
                restart();
            }else mode=start;
            return;
        }
        bool live=valid && !strncmp(cmd,"01",2);
        if(live){
            errors=retries=missing=0;
            if(!protocolKnown){mode=protocol;return;}
        }
        // Ignore missing optional PIDs, vendor-specific gear and voltage.
        if(!valid && (!strcmp(cmd,"010D") || !strcmp(cmd,"010C") || !strncmp(cmd,"010C0D",6))){
            bool busError=!reply || strstr(reply,"CAN ERROR") || strstr(reply,"UNABLE TO CONNECT");
            if(busError && ++errors>=3){restart();return;}
            // A stale bus can return only NO DATA indefinitely. Give both
            // single PIDs several turns after falling back from combined reads.
            if(!combined() && reply && (strstr(reply,"NO DATA") || strstr(reply,"NODATA"))
               && ++missing>=8){restart();return;}
        }
        if(!strcmp(cmd,"221E12")){
            if(valid){
                gearSupported=true;
                gearMisses=0;
            }else{
                if(gearMisses<3) ++gearMisses;
                if(gearMisses==3) lastGear=now; // Cool down from completion, even on timeout.
            }
            return;
        }
        if(mode==start){mode=single;return;}
        if(mode==protocol){
            protocolKnown=true;
            mode=reply && strstr(reply,"ISO 15765-4")?probe:single;
            return;
        }
        if(!combined() || strncmp(cmd,"010C0D",6)) return;
        if(mode==probe){
            // Use ELM's one-reply shortcut only after a complete, single
            // response to the unrestricted query on this connection.
            mode=valid?fast:single;
            lastAux=lastGear=now;
        }else if(!valid){
            mode=mode==fast?paired:single;
        }
    }
};
}
