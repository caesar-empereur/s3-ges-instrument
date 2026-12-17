#include "bluetooth.h"
// Arduino otherwise releases controller memory before setup() for direct NimBLE users.
#include "esp32-hal-bt-mem.h"
#include "wifi-station.h"
#include "esp_log.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"
#include <atomic>
#include <cstring>

namespace {
RadioState state;
std::atomic<bool> enabled{false}, synced{false};
std::atomic<uint16_t> handle{BLE_HS_CONN_HANDLE_NONE};
uint8_t own;
constexpr char name[]="S3-Instrument";
int event(ble_gap_event *,void *);
void failed(int code) {
    ESP_LOGW("wireless","BLE rc=%d",code);
    state.edit([](auto &s){s.status=I18N_RAD_ERROR;s.busy=false;});
}
void address(char *dst,size_t len,const uint8_t *a){
    snprintf(dst,len,"%02X:%02X:%02X:%02X:%02X:%02X",a[5],a[4],a[3],a[2],a[1],a[0]);
}
void advertise(){
    if(!enabled || !synced || handle!=BLE_HS_CONN_HANDLE_NONE || ble_gap_disc_active()) return;
    ble_hs_adv_fields fields{};
    fields.flags=BLE_HS_ADV_F_DISC_GEN|BLE_HS_ADV_F_BREDR_UNSUP;
    fields.name=(uint8_t*)name;
    fields.name_len=strlen(name);
    fields.name_is_complete=1;
    ble_gap_adv_params params{};
    params.conn_mode=BLE_GAP_CONN_MODE_UND;
    params.disc_mode=BLE_GAP_DISC_MODE_GEN;
    if(!ble_gap_adv_active()){
        int rc=ble_gap_adv_set_fields(&fields);
        if(!rc) rc=ble_gap_adv_start(own,nullptr,BLE_HS_FOREVER,&params,event,nullptr);
        if(rc){failed(rc);return;}
    }
    state.edit([](auto &s){s.status=I18N_RAD_ADV;s.busy=false;});
    ESP_LOGI("wireless","BLE advertising %s",name);
}
int event(ble_gap_event *e,void *){
    switch(e->type){
    case BLE_GAP_EVENT_DISC:{
        auto &d=e->disc;
        bool joinable=d.event_type==BLE_HCI_ADV_RPT_EVTYPE_ADV_IND ||
                      d.event_type==BLE_HCI_ADV_RPT_EVTYPE_DIR_IND;
        ble_hs_adv_fields fields{};
        if(ble_hs_adv_parse_fields(&fields,d.data,d.length_data)) break;
        state.edit([&](auto &s){
            int i=0;
            for(;i<s.count;i++) if(!memcmp(s.list[i].address,d.addr.val,6) && s.list[i].address[6]==d.addr.type) break;
            if(i==s.count){
                if(!joinable || i==RADIO_MAX) return;
                s.count++;
                auto &v=s.list[i];
                memcpy(v.address,d.addr.val,6);
                v.address[6]=d.addr.type;
                address(v.name,sizeof v.name,d.addr.val);
            }
            auto &v=s.list[i];
            v.rssi=d.rssi;
            if(fields.name_len) snprintf(v.name,sizeof v.name,"%.*s",(int)fields.name_len,fields.name);
        });
        break;
    }
    case BLE_GAP_EVENT_DISC_COMPLETE:
        advertise();
        state.edit([](auto &s){
            ESP_LOGI("wireless","BLE scan: %d devices",s.count);
            if(s.enabled && !s.count && s.status==I18N_RAD_ADV) s.status=I18N_RAD_EMPTY;
        });
        break;
    case BLE_GAP_EVENT_CONNECT:{
        if(e->connect.status){advertise();if(enabled)failed(e->connect.status);break;}
        handle=e->connect.conn_handle;
        if(!enabled){ble_gap_terminate(handle,BLE_ERR_REM_USER_CONN_TERM);break;}
        ble_gap_conn_desc desc{};
        ble_gap_conn_find(handle,&desc);
        state.edit([&](auto &s){
            s.connected=true;s.busy=false;s.status=I18N_RAD_ONLINE;
            address(s.peer,sizeof s.peer,desc.peer_ota_addr.val);
        });
        ESP_LOGI("wireless","BLE connected");
        break;
    }
    case BLE_GAP_EVENT_DISCONNECT:
        handle=BLE_HS_CONN_HANDLE_NONE;
        state.edit([](auto &s){s.connected=s.busy=false;s.peer[0]=0;s.status=s.enabled?I18N_RAD_READY:I18N_RAD_OFF;});
        advertise();
        break;
    default:break;
    }
    return 0;
}
void sync_host(){
    int rc=ble_hs_util_ensure_addr(0);
    if(!rc) rc=ble_hs_id_infer_auto(0,&own);
    if(rc){failed(rc);return;}
    uint8_t mac[6]{};
    char local[18];
    ble_hs_id_copy_addr(own,mac,nullptr);
    address(local,sizeof local,mac);
    ESP_LOGI("wireless","BLE local %s",local);
    synced=true;
    advertise();
}
void host(void *){nimble_port_run();nimble_port_freertos_deinit();}
int read_model(uint16_t,uint16_t,ble_gatt_access_ctxt *ctx,void *){
    return os_mbuf_append(ctx->om,name,strlen(name))?BLE_ATT_ERR_INSUFFICIENT_RES:0;
}
int start(){
    int rc=nimble_port_init();
    if(rc) return rc;
    ble_hs_cfg.sync_cb=sync_host;
    ble_svc_gap_init();
    ble_svc_gatt_init();
    ble_svc_gap_device_name_set(name);
    static const ble_uuid16_t service=BLE_UUID16_INIT(0x180A);
    static const ble_uuid16_t model=BLE_UUID16_INIT(0x2A24);
    static ble_gatt_chr_def chars[2]{};
    static ble_gatt_svc_def services[2]{};
    chars[0].uuid=&model.u;
    chars[0].access_cb=read_model;
    chars[0].flags=BLE_GATT_CHR_F_READ;
    services[0].type=BLE_GATT_SVC_TYPE_PRIMARY;
    services[0].uuid=&service.u;
    services[0].characteristics=chars;
    rc=ble_gatts_count_cfg(services);
    if(!rc) rc=ble_gatts_add_svcs(services);
    if(rc){nimble_port_deinit();return rc;}
    nimble_port_freertos_init(host);
    return 0;
}
}
void ble_snapshot(radio_state_t *out){state.read(out);}
void ble_command(radio_op_t op,const radio_device_t &device){
    static bool initialized=false;
    if(op==RADIO_DISABLE || op==RADIO_DROP){
        if(op==RADIO_DISABLE) enabled=false;
        if(synced){
            if(ble_gap_disc_active()) ble_gap_disc_cancel();
            if(ble_gap_conn_active()) ble_gap_conn_cancel();
            if(ble_gap_adv_active()) ble_gap_adv_stop();
            if(handle!=BLE_HS_CONN_HANDLE_NONE){
                int rc=ble_gap_terminate(handle,BLE_ERR_REM_USER_CONN_TERM);
                if(rc){failed(rc);return;}
            }
        }
        if(!enabled) state.edit([](auto &s){s={};s.status=I18N_RAD_OFF;});
        else if(handle==BLE_HS_CONN_HANDLE_NONE) advertise();
        return;
    }
    if(op==RADIO_ENABLE){
        enabled=true;
        state.edit([](auto &s){s.enabled=s.busy=true;s.status=I18N_RAD_START;});
        if(!initialized){
            int rc=start();
            if(rc){enabled=false;state.edit([](auto &s){s.enabled=false;});failed(rc);return;}
            initialized=true;
        }else advertise();
        return;
    }
    if(!synced || !enabled || handle!=BLE_HS_CONN_HANDLE_NONE) return;
    if(ble_gap_adv_active()) ble_gap_adv_stop();
    int rc;
    if(op==RADIO_SCAN){
        state.edit([](auto &s){s.count=0;s.busy=true;s.status=I18N_RAD_SEARCH;});
        ble_gap_disc_params p{};
        p.filter_duplicates=1;
        rc=ble_gap_disc(own,4000,&p,event,nullptr);
    }else{
        state.edit([](auto &s){s.busy=true;s.status=I18N_RAD_WAIT;});
        ble_addr_t addr{};
        memcpy(addr.val,device.address,6);
        addr.type=device.address[6];
        rc=ble_gap_connect(own,&addr,12000,nullptr,event,nullptr);
    }
    if(rc){advertise();failed(rc);}
}
