#pragma once
#include <cstdint>
#include <cstring>

namespace obd {
struct PollPlan {
    enum Mode { start, protocol, probe, fast, paired, single } mode=start;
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
        // A normal first request lets ELM auto-detect the vehicle protocol.
        if(mode==start){mode=valid?protocol:single;return;}
        if(mode==protocol){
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
