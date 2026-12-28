#include "elm.h"
#include "obd-ble.h"
#include "elm-poll.h"
#include "elm-trace.h"
#include "bluetooth.h"
#include "../speed/obd.h"
#include "esp_timer.h"
#include "esp_log.h"
#include "nimble/nimble_port.h"
#include "freertos/FreeRTOS.h"

namespace {
portMUX_TYPE lock=portMUX_INITIALIZER_UNLOCKED;
obd::Sample published;
obd::Vin vin;
bool takeVinRequest(){
    portENTER_CRITICAL(&lock);
    bool take=vin.status==obd::Vin::waiting;
    if(take) vin.status=obd::Vin::reading;
    portEXIT_CRITICAL(&lock);
    return take;
}
void finishVin(const char *reply){
    obd::Vin result;
    result.status=reply && result.decode(reply)?obd::Vin::ready:obd::Vin::failed;
    portENTER_CRITICAL(&lock);
    vin=result;
    portEXIT_CRITICAL(&lock);
}
obd::Decoder decoder;
uint16_t conn=BLE_HS_CONN_HANDLE_NONE,rx,tx;
ble_npl_callout timer;
bool initialized;
bool verified;
char response[256];
size_t used;
const char *pending;
unsigned step;
obd::PollPlan plan;
obd::Trace trace;
void complete(const char *cmd,bool valid,const char *reply,uint32_t now){
    plan.complete(cmd,valid,reply,now);
    if(plan.delayMs>1){
        portENTER_CRITICAL(&lock);
        trace.link.protocol[0]=0;
        trace.link.responded=false;
        portEXIT_CRITICAL(&lock);
        ESP_LOGW("OBD","retry auto detection in %u ms",plan.delayMs);
    }
}
void logReply(const char *cmd,const char *text,bool ok,uint32_t now){
    portENTER_CRITICAL(&lock);
    trace.record(cmd,text,ok,now);
    portEXIT_CRITICAL(&lock);
}
uint32_t windowStart;
unsigned speeds,rpms;
void publish(){
    portENTER_CRITICAL(&lock);
    published=decoder.data;
    portEXIT_CRITICAL(&lock);
}
void schedule(unsigned ms){
    ble_npl_callout_reset(&timer,pdMS_TO_TICKS(ms));
}
void logGearMiss(const char *reply){
    char line[81]{};
    for(size_t i=0;reply[i] && i<sizeof(line)-1;++i){
        const char c=reply[i];
        line[i]=(c=='\r' || c=='\n')?'|':(c>=32 && c<=126?c:'?');
    }
    ESP_LOGW("OBD","221E12 miss=%u cooldown=%u ms speed=%.0f rpm=%.0f reply=[%s]",
             plan.gearMisses,unsigned(plan.gearRetryMs()),decoder.data.value[obd::Speed],
             decoder.data.value[obd::Rpm],line);
}
// All transactions run on NimBLE's event queue. Never issue a second
// command until the previous ELM prompt, except for timeout recovery.
void poll(ble_npl_event *){
    if(conn==BLE_HS_CONN_HANDLE_NONE || !decoder.data.online) return;
    uint32_t now=esp_timer_get_time()/1000;
    if(pending){
        ESP_LOGW("OBD","%s timeout",pending);
        logReply(pending,"[TIMEOUT]",false,now);
        if(!strcmp(pending,"221E12")){
            decoder.data.gear=obd::Gear::unknown;
            publish();
        }
        if(!strcmp(pending,"0902")) finishVin(nullptr);
        else complete(pending,false,nullptr,now);
        if(!strcmp(pending,"221E12")) logGearMiss("[TIMEOUT]");
        pending=nullptr;
        if(plan.delayMs>1){schedule(plan.delayMs);return;}
    }
    if(plan.polling() && takeVinRequest()) pending="0902";
    else pending=plan.next(now);
    ++step;
    char cmd[10];
    int len=snprintf(cmd,sizeof cmd,"%s\r",pending);
    used=0;
    int rc=ble_gattc_write_no_rsp_flat(conn,tx,cmd,len);
    if(rc) ESP_LOGW("OBD","write rc=%d",rc);
    schedule(plan.combined() && !strncmp(pending,"010C0D",6) ? 1000 : plan.timeout());
}
int subscribed(uint16_t c,const ble_gatt_error *err,ble_gatt_attr *,void *){
    if(c!=conn || err->status) return 0;
    decoder.data.online=true;
    publish();
    ESP_LOGI("OBD","subscribed FFF1=%u FFF2=%u",rx,tx);
    schedule(100);
    return 0;
}
int found(uint16_t c,const ble_gatt_error *err,const ble_gatt_chr *ch,void *){
    if(c!=conn) return 0;
    if(!err->status){
        uint16_t uuid=ble_uuid_u16(&ch->uuid.u);
        if(uuid==0xfff1 && (ch->properties & BLE_GATT_CHR_PROP_NOTIFY)) rx=ch->val_handle;
        if(uuid==0xfff2 && (ch->properties & BLE_GATT_CHR_PROP_WRITE_NO_RSP)) tx=ch->val_handle;
    }else if(err->status==BLE_HS_EDONE && rx && tx){
        // This adapter's FFF1 CCCD immediately follows its value handle.
        uint8_t on[]={1,0};
        int rc=ble_gattc_write_flat(conn,rx+1,on,2,subscribed,nullptr);
        if(rc) ESP_LOGW("OBD","subscribe rc=%d",rc);
    }
    return 0;
}
}
obd::Vin obd::vehicle_vin(bool request){
    portENTER_CRITICAL(&lock);
    if(request && published.online && vin.status!=Vin::reading)
        vin={Vin::waiting};
    auto copy=vin;
    portEXIT_CRITICAL(&lock);
    return copy;
}
obd::Sample obd::snapshot(){
    portENTER_CRITICAL(&lock);
    auto copy=published;
    portEXIT_CRITICAL(&lock);
    return copy;
}
extern "C" void elm_diag_read(elm_link_t *link,elm_history_t *history){
    portENTER_CRITICAL(&lock);
    *link=trace.link;
    if(history) *history=trace.history;
    portEXIT_CRITICAL(&lock);
}
void elm_start(uint16_t c,const char *name){
    if(!obd_ble::allowed(name)) return;
    if(!initialized){
        ble_npl_callout_init(&timer,nimble_port_get_dflt_eventq(),poll,nullptr);
        initialized=true;
    }
    conn=c;
    portENTER_CRITICAL(&lock);
    vin={};
    trace.connect(name,esp_timer_get_time()/1000);
    portEXIT_CRITICAL(&lock);
    verified=false;
    step=tx=rx=0;
    plan={};
    windowStart=speeds=rpms=0;
    pending=nullptr;
    float bootTrip=decoder.data.bootTrip;
    decoder={};
    decoder.data.bootTrip=bootTrip;
    ble_gattc_disc_all_chrs(c,1,65535,found,nullptr);
}
void elm_stop(){
    if(initialized) ble_npl_callout_stop(&timer);
    conn=BLE_HS_CONN_HANDLE_NONE;
    portENTER_CRITICAL(&lock);
    trace.disconnect();
    vin={};
    published.online=false;
    portEXIT_CRITICAL(&lock);
    pending=nullptr;
    decoder.data.online=false;
    publish();
}
void elm_receive(const ble_gap_event *e){
    if(conn==BLE_HS_CONN_HANDLE_NONE) return;
    auto &n=e->notify_rx;
    if(n.conn_handle!=conn || n.attr_handle!=rx || !pending) return;
    for(auto *om=n.om;om;om=SLIST_NEXT(om,om_next)){
        for(unsigned i=0;i<om->om_len;i++){
            char ch=om->om_data[i];
            if(ch!='>'){
                if(used<sizeof(response)-1) response[used++]=ch;
                continue;
            }
            response[used]=0;
            uint32_t now=esp_timer_get_time()/1000;
            bool setup=!strncmp(pending,"AT",2) && strcmp(pending,"ATRV");
            bool isVin=!strcmp(pending,"0902");
            if(isVin) finishVin(response);
            bool ok=!isVin && !setup && decoder.parse(pending,response,now);
            logReply(pending,response,ok,now);
            auto previous=plan.mode;
            if(!isVin) complete(pending,ok,response,now);
            if(setup || !strcmp(pending,"0100") || strstr(response,"CAN ERROR"))
                ESP_LOGI("OBD","%s reply=[%s]",pending,response);
            if(previous!=plan.mode) ESP_LOGI("OBD","poll mode=%d after %s",int(plan.mode),pending);
            if(!strcmp(pending,"221E12")){
                if(!ok) logGearMiss(response);
                static auto previousGear=obd::Gear::unknown;
                const auto gear=decoder.data.gear;
                if(gear!=previousGear){
                    static constexpr const char *names[]={"--","P","R","N","D1","D2","D3","D4","D5","D6","D7","D8"};
                    ESP_LOGI("OBD","221E12 gear=%s speed=%.0f rpm=%.0f",names[unsigned(gear)],
                        decoder.data.value[obd::Speed],decoder.data.value[obd::Rpm]);
                    previousGear=gear;
                }
                publish();
            }else if(ok) publish();
            if(ok){
                if(!windowStart) windowStart=now;
                if(decoder.data.stamp[obd::Speed]==now) ++speeds;
                if(decoder.data.stamp[obd::Rpm]==now) ++rpms;
            }
            if(windowStart && now-windowStart>=3000){
                ble_gap_conn_desc desc{};
                ble_gap_conn_find(conn,&desc);
                ESP_LOGI("OBD","rate speed=%u rpm=%u in %u ms BLE=%u us",speeds,rpms,
                         unsigned(now-windowStart),unsigned(desc.conn_itvl)*1250);
                windowStart=now;
                speeds=rpms=0;
            }
            // ATRV alone only proves the adapter has power. Wait for ECU data.
            if(ok && !verified && pending[0]=='0' && pending[1]=='1'){
                verified=true;
                ble_obd_verified();
            }
            if((step<9 || step%50==0) && !setup && !isVin) ESP_LOGI("OBD","%s valid=%d speed=%.0f rpm=%.0f samples=%lu",
                pending,ok,decoder.data.value[obd::Speed],decoder.data.value[obd::Rpm],(unsigned long)decoder.data.received);
            pending=nullptr;
            schedule(plan.delayMs);
            return;
        }
    }
}
