#pragma once
#include <cstring>
#include "elm-diag.h"

namespace obd {
struct Trace {
    elm_link_t link{};
    elm_history_t history{};
    static void copy(char *dst,size_t capacity,const char *src,size_t n){
        if(n>=capacity) n=capacity-1;
        memcpy(dst,src,n);
        dst[n]=0;
    }
    void connect(const char *name,uint32_t now){
        uint32_t session=link.session+1;
        link={};
        link.session=session;
        link.connected=true;
        link.connected_at=now;
        copy(link.name,sizeof link.name,name,strlen(name));
        history.head=history.count=0;
    }
    void disconnect(){
        link.connected=false;
        link.responded=false;
    }
    void append(const char *cmd,const char *text,size_t len){
        auto &row=history.lines[history.head];
        copy(row.command,sizeof row.command,cmd,strlen(cmd));
        copy(row.reply,sizeof row.reply,text,len);
        history.head=(history.head+1)%ELM_LINES;
        if(history.count<ELM_LINES) ++history.count;
    }
    void record(const char *cmd,const char *raw,bool valid,uint32_t now){
        if(valid && cmd[0]=='0' && cmd[1]=='1'){
            link.responded=true;
            link.ecu_at=now;
        }
        // Drop the echoed command and prompt, retaining all ECU reply lines.
        bool wrote=false;
        for(const char *p=raw;*p;){
            char line[256];
            size_t n=0;
            while(*p && *p!='\r' && *p!='\n' && *p!='>'){
                unsigned char c=*p++;
                if(n<sizeof(line)-1) line[n++]=(c>=32 && c<=126)?c:'?';
            }
            if(*p) ++p;
            while(n && line[n-1]==' ') --n;
            line[n]=0;
            if(!n || !strcmp(line,cmd)) continue;
            if(!wrote && strcmp(line,"?") && strcmp(line,"NO DATA") && line[0]!='['){
                if(!strcmp(cmd,"ATI")) copy(link.version,sizeof link.version,line,n);
                if(!strcmp(cmd,"ATDP")) copy(link.protocol,sizeof link.protocol,line,n);
            }
            for(size_t pos=0;pos<n;pos+=ELM_WIDTH)
                append(pos?"":cmd,line+pos,n-pos);
            wrote=true;
        }
        if(!wrote) append(cmd,"[EMPTY]",7);
    }
};
}
