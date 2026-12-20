#include "elm.h"
#include "bluetooth.h"
#include "../speed/obd.h"
#include "esp_timer.h"
#include "esp_log.h"
#include "nimble/nimble_port.h"
#include "freertos/FreeRTOS.h"

namespace {
portMUX_TYPE lock=portMUX_INITIALIZER_UNLOCKED;
obd::Sample published;
obd::Decoder decoder;
uint16_t conn=BLE_HS_CONN_HANDLE_NONE,rx,tx;
ble_npl_callout timer;
bool initialized;
bool verified;
char response[256];
size_t used;
const char *pending;
unsigned step,slow;
const char *const auxiliary[]={"0105","ATRV","012F","015C","015E","0144","010B","0133","0101"};
void publish(){
    portENTER_CRITICAL(&lock);
    published=decoder.data;
    portEXIT_CRITICAL(&lock);
}
void schedule(unsigned ms){
    ble_npl_callout_reset(&timer,pdMS_TO_TICKS(ms));
}
// All transactions run on NimBLE's event queue. Never issue a second
// command until the previous ELM prompt, except for timeout recovery.
void poll(ble_npl_event *){
    if(conn==BLE_HS_CONN_HANDLE_NONE || !decoder.data.online) return;
    if(pending) ESP_LOGW("OBD","%s timeout",pending);
    unsigned phase=step++%5;
    pending=phase==4 ? auxiliary[slow++%(sizeof auxiliary/sizeof auxiliary[0])] : (phase%2 ? "010C":"010D");
    char cmd[8];
    int len=snprintf(cmd,sizeof cmd,"%s\r",pending);
    used=0;
    int rc=ble_gattc_write_no_rsp_flat(conn,tx,cmd,len);
    if(rc) ESP_LOGW("OBD","write rc=%d",rc);
    schedule(step==1 ? 12000 : 2500);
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
obd::Sample obd::snapshot(){
    portENTER_CRITICAL(&lock);
    auto copy=published;
    portEXIT_CRITICAL(&lock);
    return copy;
}
void elm_start(uint16_t c){
    if(!initialized){
        ble_npl_callout_init(&timer,nimble_port_get_dflt_eventq(),poll,nullptr);
        initialized=true;
    }
    conn=c;
    verified=false;
    step=slow=tx=rx=0;
    pending=nullptr;
    float bootTrip=decoder.data.bootTrip;
    decoder={};
    decoder.data.bootTrip=bootTrip;
    ble_gattc_disc_all_chrs(c,1,65535,found,nullptr);
}
void elm_stop(){
    if(initialized) ble_npl_callout_stop(&timer);
    conn=BLE_HS_CONN_HANDLE_NONE;
    pending=nullptr;
    decoder.data.online=false;
    publish();
}
void elm_receive(const ble_gap_event *e){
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
            bool ok=decoder.parse(pending,response,esp_timer_get_time()/1000);
            if(ok) publish();
            // ATRV alone only proves the adapter has power. Wait for ECU data.
            if(ok && !verified && pending[0]=='0' && pending[1]=='1'){
                verified=true;
                ble_obd_verified();
            }
            if(step<6 || step%25==0) ESP_LOGI("OBD","%s valid=%d speed=%.0f rpm=%.0f samples=%lu",
                pending,ok,decoder.data.value[obd::Speed],decoder.data.value[obd::Rpm],(unsigned long)decoder.data.received);
            pending=nullptr;
            schedule(8);
            return;
        }
    }
}
