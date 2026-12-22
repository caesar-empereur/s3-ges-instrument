#pragma once
#include <cstdint>
#include <cstring>

namespace obd {
struct PollPlan {
    enum Mode { start, protocol, probe, fast, paired, single } mode=start;
    unsigned phase=0,slow=0;
    uint32_t lastAux=0;
    bool combined() const {return mode==probe || mode==fast || mode==paired;}
    const char *next(uint32_t now){
        static const char *const auxiliary[]={"0105","ATRV","012F","015C","015E","0144","010B","0133","0101"};
        if(mode==protocol) return "ATDP";
        if(mode==start) return "010D";
        if(mode==probe) return "010C0D";
        if(mode==single){
            unsigned slot=phase++%5;
            if(slot!=4) return slot%2?"010C":"010D";
        }else if(now-lastAux<450){
            return mode==fast?"010C0D1":"010C0D";
        }
        lastAux=now;
        return auxiliary[slow++%(sizeof auxiliary/sizeof auxiliary[0])];
    }
    void complete(const char *cmd,bool valid,const char *reply,uint32_t now){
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
            lastAux=now;
        }else if(!valid){
            mode=mode==fast?paired:single;
        }
    }
};
}
