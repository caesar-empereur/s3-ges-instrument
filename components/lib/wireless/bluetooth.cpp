#include "bluetooth.h"
// Arduino otherwise releases controller memory before setup() for direct NimBLE users.
#include "esp32-hal-bt-mem.h"
#include "wifi-station.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "nvs.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "host/ble_hs.h"
#include "host/ble_store.h"
#include "host/ble_sm.h"
extern "C" void ble_store_config_init(void);
#include "elm.h"
#include "obd-ble.h"
#include "yk20.h"
#include "muzhten.h"
#include "host/util/util.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"
#include <atomic>
#include <cstring>

namespace {
RadioState state;
std::atomic<bool> enabled{false}, synced{false};
std::atomic<uint16_t> handle{BLE_HS_CONN_HANDLE_NONE};
// The host and the radio worker share these two records under state.edit().
struct Peer {
    char name[40];
    uint8_t address[7]; // 6 bytes plus BLE address type
};
Peer selected{},pendingSave{};
yk20::Filter remote;
std::atomic<uint32_t> pagePress{0};
std::atomic<uint32_t> obdSeen{0};
uint8_t watchAddress[7]{}; // Protected by state.edit(), like selected.
std::atomic<bool> backgroundScan{false};
// Only the radio worker touches the saved profile and retry timers.
Peer saved{};
Peer manual{};
uint32_t manualDeadline=0;
bool retry=false;
uint32_t due=0,delaySeconds=2;
Peer peerOf(const radio_device_t &device){
    Peer p{};
    strlcpy(p.name,device.name,sizeof p.name);
    memcpy(p.address,device.address,sizeof p.address);
    return p;
}
bool persist(const Peer &p){
    nvs_handle_t h;
    esp_err_t rc=nvs_open("obd_ble",NVS_READWRITE,&h);
    if(rc==ESP_OK){
        rc=p.name[0]?nvs_set_blob(h,"peer_v1",&p,sizeof p):nvs_erase_key(h,"peer_v1");
        if(!p.name[0] && rc==ESP_ERR_NVS_NOT_FOUND) rc=ESP_OK;
        if(rc==ESP_OK) rc=nvs_commit(h);
        nvs_close(h);
    }
    ESP_LOGI("wireless","save OBD %s: %s",p.name,esp_err_to_name(rc));
    return rc==ESP_OK;
}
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
    if(!enabled || !synced || handle!=BLE_HS_CONN_HANDLE_NONE || ble_gap_conn_active()) return;
    if(!backgroundScan && ble_gap_disc_active()) return;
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
// Require a current complete name, including adapters which put it only
// in the scan response. Never connect first to interrogate unnamed peers.
obd_ble::Name reportedName(const ble_gap_disc_desc &d){
    if(d.event_type!=BLE_HCI_ADV_RPT_EVTYPE_ADV_IND &&
       d.event_type!=BLE_HCI_ADV_RPT_EVTYPE_DIR_IND &&
       d.event_type!=BLE_HCI_ADV_RPT_EVTYPE_SCAN_RSP) return obd_ble::Name::absent;
    ble_hs_adv_fields fields{};
    if(ble_hs_adv_parse_fields(&fields,d.data,d.length_data)) return obd_ble::Name::rejected;
    return obd_ble::classify(fields.name,fields.name_len,fields.name_is_complete);
}
void remoteReport(const ble_gap_disc_desc &d){
    if(d.addr.type!=BLE_ADDR_PUBLIC || memcmp(d.addr.val,yk20::address,6)) return;
    uint32_t now=esp_timer_get_time()/1000;
    if(remote.accept(d.addr.val,d.data,d.length_data,now)){
        pagePress.store(now ? now : 1);
        ESP_LOGI("YK20","event=%02X rssi=%d",d.data[11],d.rssi);
    }
}
// Dedicated central connection. The OBD handler must never see HID events.
namespace handset {
// All UI fields, observed addresses and timestamps share the radio mutex.
// Only the radio worker starts connections or writes the selected address to NVS.
std::atomic<uint16_t> link{BLE_HS_CONN_HANDLE_NONE};
std::atomic<muzhten::Key> key{muzhten::Key::none};
std::atomic<bool> connecting{false}, savePending{false};
std::atomic<bool> ready{false};
uint32_t seen=0,deadline=0,nextJoin=0;
muzhten::Decoder decoder;
bool profile(uint8_t *addr,bool load){
    nvs_handle_t h;
    if(nvs_open("remote_ble",load?NVS_READONLY:NVS_READWRITE,&h)!=ESP_OK) return false;
    size_t size=7;
    esp_err_t rc=load?nvs_get_blob(h,"addr",addr,&size):
        addr?nvs_set_blob(h,"addr",addr,7):nvs_erase_key(h,"addr");
    if(!load && rc==ESP_ERR_NVS_NOT_FOUND) rc=ESP_OK;
    if(!load && rc==ESP_OK) rc=nvs_commit(h);
    nvs_close(h);
    return rc==ESP_OK && size==7;
}
void restore(){
    uint8_t addr[7]{};
    if(profile(addr,true) && addr[6]<=3)
        state.edit([&](auto &s){
            auto &r=s.remote;
            r.selected=r.paired=true;
            memcpy(r.peer,addr,7);
            r.status=I18N_REMOTE_LOST;
        });
}
void observe(const ble_gap_disc_desc &d){
    if(d.event_type!=BLE_HCI_ADV_RPT_EVTYPE_ADV_IND &&
       d.event_type!=BLE_HCI_ADV_RPT_EVTYPE_SCAN_RSP) return;
    ble_hs_adv_fields f{};
    if(ble_hs_adv_parse_fields(&f,d.data,d.length_data) ||
       !muzhten::matches(f.name,f.name_len,f.name_is_complete)) return;
    uint8_t addr[7];
    memcpy(addr,d.addr.val,6); addr[6]=d.addr.type;
    state.edit([&](auto &s){
        auto &r=s.remote;
        if(r.selected && !memcmp(addr,r.peer,7)) seen=esp_timer_get_time()/1000;
        if(!s.scanning || (r.selected && !memcmp(addr,r.peer,7))) return;
        int i=0;
        while(i<r.count && memcmp(addr,r.found[i],7)) ++i;
        if(i==REMOTE_MAX) return;
        if(i==r.count) memcpy(r.found[r.count++],addr,7);
        r.rssi[i]=d.rssi;
    });
}
void closeLink(uint16_t c){
    if(c!=BLE_HS_CONN_HANDLE_NONE && c==link)
        ble_gap_terminate(c,BLE_ERR_REM_USER_CONN_TERM);
}
void status(i18n_text_id_t id,int rc=0){
    state.edit([&](auto &s){
        auto &r=s.remote;
        if(!r.selected || !enabled) return;
        r.error=rc;r.status=id;r.ready=id==I18N_RAD_ONLINE;
        if(r.ready) r.paired=true;
        r.busy=id==I18N_RAD_WAIT || id==I18N_REMOTE_PAIR || id==I18N_REMOTE_HID;
    });
}
void fail(uint16_t c,i18n_text_id_t id,int rc){
    ESP_LOGW("MUZ","stage=%d rc=%d",int(id),rc);
    status(id,rc);
    closeLink(c);
}
// HID input reports may move between remote firmware revisions. Discover
// Report, CCCD and Report Reference rather than assuming handles 27/28/29.
struct Input {uint16_t value,end,cccd,ref; uint8_t id=0; bool active=false;};
Input inputs[10];
unsigned count,index;
void nextReport(uint16_t c);
int subscribed(uint16_t c,const ble_gatt_error *err,ble_gatt_attr*,void*){
    if(c!=link || index>=count) return 0;
    auto &in=inputs[index];
    in.active=!err->status;
    ESP_LOGI("MUZ","subscription id=%u handle=%u rc=%d",in.id,in.value,err->status);
    ++index;nextReport(c);
    return 0;
}
int identified(uint16_t c,const ble_gatt_error *err,ble_gatt_attr *a,void*){
    if(c!=link) return 0;
    uint8_t id[2],on[]={1,0};
    uint16_t n=0;
    if(err->status || !a || ble_hs_mbuf_to_flat(a->om,id,sizeof id,&n) ||
       n!=2 || id[1]!=1){
        ++index;nextReport(c);return 0;
    }
    inputs[index].id=id[0];
    int rc=ble_gattc_write_flat(c,inputs[index].cccd,on,2,subscribed,nullptr);
    if(rc) fail(c,I18N_REMOTE_HID_FAIL,rc);
    return 0;
}
int descriptor(uint16_t c,const ble_gatt_error *err,uint16_t,const ble_gatt_dsc *d,void*){
    if(c!=link || index>=count) return 0;
    auto &in=inputs[index];
    if(!err->status){
        auto uuid=ble_uuid_u16(&d->uuid.u);
        if(uuid==0x2902) in.cccd=d->handle;
        if(uuid==0x2908) in.ref=d->handle;
    }else if(err->status==BLE_HS_EDONE && in.cccd && in.ref){
        int rc=ble_gattc_read(c,in.ref,identified,nullptr);
        if(rc) fail(c,I18N_REMOTE_HID_FAIL,rc);
    }else {++index;nextReport(c);}
    return 0;
}
void nextReport(uint16_t c){
    if(index>=count){
        for(unsigned i=0;i<count;i++) if(inputs[i].active && inputs[i].id==1){
            ready=true;status(I18N_RAD_ONLINE);savePending=true;
            ESP_LOGI("MUZ","remote ready, inputs=%u",count);
            return;
        }
        fail(c,I18N_REMOTE_HID_FAIL,BLE_HS_ENOENT);return;
    }
    auto &in=inputs[index];
    int rc=ble_gattc_disc_all_dscs(c,in.value,in.end,descriptor,nullptr);
    if(rc) fail(c,I18N_REMOTE_HID_FAIL,rc);
}
int characteristic(uint16_t c,const ble_gatt_error *err,const ble_gatt_chr *ch,void*){
    if(c!=link) return 0;
    if(!err->status){
        if(count && !inputs[count-1].end) inputs[count-1].end=ch->def_handle-1;
        if(ble_uuid_u16(&ch->uuid.u)==0x2a4d && (ch->properties & BLE_GATT_CHR_PROP_NOTIFY)
           && count<sizeof inputs/sizeof inputs[0]) inputs[count++]={ch->val_handle,0,0,0};
    }else if(err->status==BLE_HS_EDONE){
        if(count && !inputs[count-1].end) inputs[count-1].end=0xffff;
        nextReport(c);
    }else fail(c,I18N_REMOTE_HID_FAIL,err->status);
    return 0;
}
int events(ble_gap_event *e,void*){
    switch(e->type){
    case BLE_GAP_EVENT_CONNECT:{
        if(e->connect.status){
            ESP_LOGW("MUZ","connection failed rc=%d",e->connect.status);
            status(I18N_REMOTE_JOIN_FAIL,e->connect.status);
            connecting=false; break;
        }
        link=e->connect.conn_handle;
        if(!connecting.exchange(false) || !enabled){closeLink(link);break;}
        status(I18N_REMOTE_PAIR);
        int rc=ble_gap_security_initiate(link);
        ESP_LOGI("MUZ","pair start rc=%d",rc);
        if(rc && rc!=BLE_HS_EALREADY) fail(link,I18N_REMOTE_PAIR_FAIL,rc);
        break;}
    case BLE_GAP_EVENT_ENC_CHANGE:{
        if(e->enc_change.conn_handle!=link || ready) break;
        int rc=e->enc_change.status;
        ESP_LOGI("MUZ","pair complete rc=%d",rc);
        if(rc){fail(link,I18N_REMOTE_PAIR_FAIL,rc);break;}
        status(I18N_REMOTE_HID);
        count=index=0;
        rc=ble_gattc_disc_all_chrs(link,1,65535,characteristic,nullptr);
        if(rc) fail(link,I18N_REMOTE_HID_FAIL,rc);
        break;}
    case BLE_GAP_EVENT_NOTIFY_RX:{
        auto &rx=e->notify_rx;
        if(!enabled || !ready || rx.conn_handle!=link) break;
        unsigned slot=0;
        while(slot<count && inputs[slot].value!=rx.attr_handle) ++slot;
        if(slot==count || !inputs[slot].active) break;
        uint8_t p[16]={};
        uint16_t n=0;
        if(ble_hs_mbuf_to_flat(rx.om,p,sizeof p,&n) || !n) break;
        if(inputs[slot].id!=1) break;
        uint32_t now=esp_timer_get_time()/1000;
        auto k=muzhten::Key::none;
        if(n==10) k=decoder.wide(p,now);
        else if(n==4 || (n==5 && p[0]==1)) k=decoder.feed(p+n-4,now);
        if(k!=muzhten::Key::none){
            key=k;
            ESP_LOGI("MUZ","key=%u",unsigned(k));
        }
        break;}
    case BLE_GAP_EVENT_REPEAT_PAIRING:{
        // Do not silently discard a stored bond. Forget it only on explicit user action.
        ESP_LOGW("MUZ","repeat pairing requested; forget remote and pair again");
        return BLE_GAP_REPEAT_PAIRING_IGNORE;}
    case BLE_GAP_EVENT_DISCONNECT:
        ready=false;
        decoder={};
        key=muzhten::Key::reset;
        state.edit([&](auto &s){
            seen=0;
            auto &r=s.remote;
            if(r.selected && (r.ready || r.busy)){
                r.status=r.ready?I18N_REMOTE_LOST:I18N_REMOTE_JOIN_FAIL;
                r.ready=r.busy=false;r.error=e->disconnect.reason;
            }
        });
        link=BLE_HS_CONN_HANDLE_NONE;
        ESP_LOGI("MUZ","disconnect=%d",e->disconnect.reason);
        break;
    default:break;
    }
    return 0;
}
void cancel(){
    if(connecting.exchange(false)) ble_gap_conn_cancel();
    closeLink(link);
    ready=false;savePending=false;key=muzhten::Key::reset;
    nextJoin=deadline=0;
    state.edit([](auto &s){s.remote={};seen=0;});
}
void command(radio_op_t op,const radio_device_t &device){
    if(op==REMOTE_DISCONNECT){
        state.edit([](auto &s){
            auto &r=s.remote;
            r.ready=r.busy=false;r.status=I18N_RAD_READY;r.error=0;
            seen=0;
        });
        deadline=0;
        closeLink(link);
        return;
    }
    if(op==REMOTE_DROP){
        ble_addr_t addr{};
        bool selectedPeer=false;
        state.edit([&](auto &s){
            selectedPeer=s.remote.selected;
            memcpy(addr.val,s.remote.peer,6);
            addr.type=s.remote.peer[6];
        });
        cancel();
        int rc=selectedPeer?ble_store_util_delete_peer(&addr):0;
        bool cleared=profile(nullptr,false) && (!rc || rc==BLE_HS_ENOENT);
        state.edit([&](auto &s){s.remote.status=cleared?I18N_REMOTE_FORGOT:I18N_RAD_ERROR;});
        return;
    }
    if(link!=BLE_HS_CONN_HANDLE_NONE || connecting) return;
    uint32_t now=esp_timer_get_time()/1000;
    state.edit([&](auto &s){
        auto &r=s.remote;
        if(r.busy || s.scanning) return;
        if(op==REMOTE_JOIN){
            if(r.selected) return;
            int i=0;
            while(i<r.count && memcmp(device.address,r.found[i],7)) ++i;
            if(i==r.count) return;
            r.selected=true;memcpy(r.peer,device.address,7);
            --r.count;
            memcpy(r.found[i],r.found[r.count],7);
            r.rssi[i]=r.rssi[r.count];
        }
        if(!r.selected) return;
        r.status=I18N_RAD_WAIT;r.busy=true;r.error=0;
        seen=0;nextJoin=0;deadline=now+8000;
    });
}
void tick(uint32_t now){
    if(savePending.exchange(false)){
        uint8_t a[7];state.edit([&](auto &s){memcpy(a,s.remote.peer,7);});
        if(!profile(a,false)) state.edit([](auto &s){s.remote.paired=false;s.remote.status=I18N_REMOTE_STORE;});
    }
    if(deadline && int32_t(now-deadline)>=0){
        deadline=0;
        bool timed=false;
        state.edit([&](auto &s){
            auto &r=s.remote;
            if(r.busy && r.selected){
                timed=true;r.busy=false;r.status=I18N_REMOTE_JOIN_FAIL;r.error=BLE_HS_ETIMEOUT;
            }
        });
        if(timed){
            if(connecting.exchange(false)) ble_gap_conn_cancel();
            closeLink(link);
        }
    }
}
bool takePeer(ble_addr_t &peer,uint32_t now){
    if(connecting || link!=BLE_HS_CONN_HANDLE_NONE || (nextJoin && int32_t(now-nextJoin)<0)) return false;
    bool found=false;
    state.edit([&](auto &s){
        auto &r=s.remote;
        if(!r.selected || (r.status!=I18N_RAD_WAIT && r.status!=I18N_REMOTE_LOST) ||
           !obd_ble::recent(now,seen)) return;
        memcpy(peer.val,r.peer,6);peer.type=r.peer[6];seen=0;found=true;
        r.status=I18N_RAD_WAIT;r.busy=true;r.error=0;
    });
    if(found){connecting=true;nextJoin=now+5000;deadline=now+16000;}
    return found;
}
}
// Never put background reports in the manual scan list or touch LVGL here.
int monitorEvent(ble_gap_event *e,void *){
    if(e->type!=BLE_GAP_EVENT_DISC || !enabled) return 0;
    auto &d=e->disc;
    remoteReport(d);
    handset::observe(d);
    if(handle!=BLE_HS_CONN_HANDLE_NONE) return 0;
    bool watching=false;
    state.edit([&](auto &){
        watching=d.addr.type==watchAddress[6] && !memcmp(d.addr.val,watchAddress,6);
    });
    if(watching){
        auto verdict=reportedName(d);
        if(verdict==obd_ble::Name::accepted) obdSeen=uint32_t(esp_timer_get_time()/1000);
        else if(verdict==obd_ble::Name::rejected) obdSeen=0;
    }
    return 0;
}
void stopMonitor(){
    if(backgroundScan && ble_gap_disc_active()) ble_gap_disc_cancel();
    backgroundScan=false;
    obdSeen=0;
}
bool handsetBusy(){
    return handset::connecting || (handset::link!=BLE_HS_CONN_HANDLE_NONE && !handset::ready);
}
void startMonitor(){
    // The controller may retry link establishment after CONNECT returns.
    // A new scan would take the radio and cause BLE_HS_EBUSY on that retry.
    if(handsetBusy()) return;
    static bool active=false;
    const bool seeking=handset::link==BLE_HS_CONN_HANDLE_NONE ||
                       ((retry || manual.name[0]) && handle==BLE_HS_CONN_HANDLE_NONE);
    // A manual connection can replace the saved peer while the passive
    // remote scan is running. Restart it on disconnect with the new address.
    const Peer &target=manual.name[0]?manual:saved;
    if(backgroundScan && (active!=seeking || memcmp(watchAddress,target.address,sizeof watchAddress))) stopMonitor();
    if(ble_gap_disc_active() || ble_gap_conn_active()) return;
    active=seeking;
    state.edit([&](auto &){memcpy(watchAddress,target.address,sizeof watchAddress);});
    ble_gap_disc_params scan{};
    // Either device may put its complete name in the scan response.
    scan.passive=!seeking;
    scan.filter_duplicates=0;
    // 30 ms in each 100 ms. Repeated broadcasts tolerate gaps for BLE/Wi-Fi.
    scan.itvl=160;
    scan.window=48;
    int rc=ble_gap_disc(own,BLE_HS_FOREVER,&scan,monitorEvent,nullptr);
    backgroundScan=rc==0;
    if(rc) ESP_LOGW("YK20","scan rc=%d",rc);
    else ESP_LOGI("YK20","listening, BLE link=%d",handle!=BLE_HS_CONN_HANDLE_NONE);
}
int event(ble_gap_event *e,void *){
    switch(e->type){
    case BLE_GAP_EVENT_DISC:{
        auto &d=e->disc;
        remoteReport(d);
        handset::observe(d);
        ble_hs_adv_fields f{};
        if((d.event_type!=BLE_HCI_ADV_RPT_EVTYPE_ADV_IND &&
            d.event_type!=BLE_HCI_ADV_RPT_EVTYPE_SCAN_RSP) ||
           ble_hs_adv_parse_fields(&f,d.data,d.length_data) || !f.name || !f.name_len ||
           !f.name_is_complete || f.name_len>=sizeof(radio_device_t::name) ||
           memchr(f.name,0,f.name_len) || muzhten::matches(f.name,f.name_len,true)) break;
        const bool supported=obd_ble::classify(f.name,f.name_len,true)==obd_ble::Name::accepted;
        state.edit([&](auto &s){
            if(!s.scanning) return;
            int i=0;
            for(;i<s.count;i++) if(!memcmp(s.list[i].address,d.addr.val,6) && s.list[i].address[6]==d.addr.type) break;
            if(i==RADIO_MAX){
                if(!supported) return;
                while(i && !s.list[i-1].unsupported) --i;
                if(!i) return;
                --i;
            }
            if(i==s.count) ++s.count;
            auto &v=s.list[i];
            v={};
            memcpy(v.address,d.addr.val,6);
            v.address[6]=d.addr.type;
            memcpy(v.name,f.name,f.name_len);
            v.unsupported=!supported;
            v.rssi=d.rssi;
        });
        break;
    }
    case BLE_GAP_EVENT_DISC_COMPLETE:
        state.edit([](auto &s){
            s.scanning=false;
            if(s.enabled && !s.connected) s.status=I18N_RAD_READY;
        });
        advertise();
        state.edit([](auto &s){
            if(s.enabled && !s.count && !s.remote.count && s.status!=I18N_RAD_ERROR) s.status=I18N_RAD_EMPTY;
        });
        break;
    case BLE_GAP_EVENT_CONNECT:{
        if(e->connect.status){advertise();if(enabled)failed(e->connect.status);break;}
        handle=e->connect.conn_handle;
        if(!enabled){ble_gap_terminate(handle,BLE_ERR_REM_USER_CONN_TERM);break;}
        ble_gap_conn_desc desc{};
        if(ble_gap_conn_find(handle,&desc)){
            ble_gap_terminate(handle,BLE_ERR_REM_USER_CONN_TERM);
            break;
        }
        bool central=desc.role==BLE_GAP_ROLE_MASTER;
        Peer peer{};
        bool accepted=false;
        state.edit([&](auto &s){
            if(central){
                peer=selected;
                if(!obd_ble::allowed(peer.name) || peer.address[6]!=desc.peer_ota_addr.type ||
                   memcmp(peer.address,desc.peer_ota_addr.val,6)) return;
            }
            // Only a matching, explicitly selected OBD link can replace the saved peer.
            if(central) pendingSave=peer;
            accepted=true;
            s.connected=true;s.busy=false;s.status=I18N_RAD_ONLINE;
            address(s.mac,sizeof s.mac,desc.peer_ota_addr.val);
            memcpy(s.connected_address,desc.peer_ota_addr.val,6);
            s.connected_address[6]=desc.peer_ota_addr.type;
            strlcpy(s.peer,central?peer.name:"BLE",sizeof s.peer);
        });
        if(!accepted){
            ble_gap_terminate(handle,BLE_ERR_REM_USER_CONN_TERM);
            break;
        }
        ESP_LOGI("wireless","BLE connected %s",central?peer.name:"BLE");
        if(central) elm_start(handle,peer.name);
        break;
    }
    case BLE_GAP_EVENT_NOTIFY_RX:
        elm_receive(e);
        break;
    case BLE_GAP_EVENT_DISCONNECT:
        elm_stop();
        handle=BLE_HS_CONN_HANDLE_NONE;
        state.edit([](auto &s){
            selected={};
            s.connected=s.busy=false;s.peer[0]=s.mac[0]=0;
            s.status=s.enabled?I18N_RAD_READY:I18N_RAD_OFF;
        });
        ESP_LOGI("wireless","BLE disconnected reason=%d",e->disconnect.reason);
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
void connectPeer(const Peer &p,bool automatic){
    if(!obd_ble::allowed(p.name)){failed(BLE_HS_EINVAL);return;}
    if(ble_gap_adv_active()) ble_gap_adv_stop();
    state.edit([&](auto &s){
        selected=p;
        strlcpy(s.peer,p.name,sizeof s.peer);
        s.busy=true;s.status=I18N_RAD_WAIT;
    });
    ble_addr_t addr{};
    memcpy(addr.val,p.address,6);
    addr.type=p.address[6];
    // OBD sends short request/response pairs. Ask for 7.5–10 ms intervals.
    ble_gap_conn_params fast{};
    fast.scan_itvl=fast.scan_window=BLE_GAP_SCAN_FAST_WINDOW;
    fast.itvl_min=6;
    fast.itvl_max=8;
    fast.supervision_timeout=256;
    ESP_LOGI("wireless","BLE %s %s",automatic?"reconnect":"join",p.name);
    int rc=ble_gap_connect(own,&addr,automatic?4000:12000,&fast,event,nullptr);
    if(rc){advertise();failed(rc);}
}
void host(void *){nimble_port_run();nimble_port_freertos_deinit();}
int read_model(uint16_t,uint16_t,ble_gatt_access_ctxt *ctx,void *){
    return os_mbuf_append(ctx->om,name,strlen(name))?BLE_ATT_ERR_INSUFFICIENT_RES:0;
}
int start(){
    int rc=nimble_port_init();
    if(rc) return rc;
    ble_hs_cfg.sync_cb=sync_host;
    // HID peripherals can require bonding and key distribution across power cycles.
    ble_hs_cfg.sm_bonding=1;
    ble_hs_cfg.sm_our_key_dist=BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_hs_cfg.sm_their_key_dist=BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_store_config_init();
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
muzhten::Key muzhten::take(){
    return handset::key.exchange(Key::none);
}
void ble_snapshot(radio_state_t *out){state.read(out);}
bool ble_monitor_pending(){
    // While initiating a connection NimBLE cannot scan. Resume promptly
    // after the connection completes, without polling rapidly in steady state.
    return enabled && synced && !backgroundScan && !ble_gap_disc_active();
}
bool ble_take_page_press(){
    uint32_t stamp=pagePress.exchange(0);
    return stamp && enabled && (uint32_t)(esp_timer_get_time()/1000)-stamp<750;
}
void ble_restore(){
    nvs_handle_t h;
    Peer p{};
    radio_device_t d{};
    if(nvs_open("obd_ble",NVS_READONLY,&h)==ESP_OK){
        size_t size=sizeof p;
        esp_err_t rc=nvs_get_blob(h,"peer_v1",&p,&size);
        nvs_close(h);
        if(rc==ESP_OK && size==sizeof p && !p.name[39] && obd_ble::allowed(p.name) && p.address[6]<=3){
            strlcpy(d.name,p.name,sizeof d.name);
            memcpy(d.address,p.address,sizeof d.address);
        }
    }
    // The remote also works without a saved or powered OBD adapter.
    if(!radio_submit(true,RADIO_ENABLE,&d,nullptr)) ESP_LOGW("wireless","BLE startup enqueue failed");
}
static void remember(const Peer &p){
    static bool unsaved=false;
    if(unsaved || memcmp(&saved,&p,sizeof p)) unsaved=!persist(p);
    saved=p;
    state.edit([&](auto &s){
        memcpy(s.obd_address,p.address,7);
        s.obd_saved=true;s.obd_save_failed=unsaved;
    });
}
void ble_tick(){
    if(!enabled || !synced) return;
    Peer p{};
    state.edit([&](auto &){p=pendingSave;pendingSave={};});
    if(p.name[0]){
        remember(p);
        retry=true;
        delaySeconds=2;
        ESP_LOGI("wireless","OBD connected: %s",p.name);
    }
    startMonitor();
    uint32_t now=esp_timer_get_time()/1000;
    handset::tick(now);
    if(manual.name[0]){
        if(handle!=BLE_HS_CONN_HANDLE_NONE){manual={};return;}
        if(backgroundScan && obd_ble::recent(now,obdSeen.exchange(0))){
            stopMonitor();
            connectPeer(manual,false);
            manual={};
        }else if(int32_t(now-manualDeadline)>=0){
            manual={};
            stopMonitor();
            advertise();
            failed(BLE_HS_ETIMEOUT);
        }
        return;
    }
    if(handle!=BLE_HS_CONN_HANDLE_NONE) due=now+2000;
    if(ble_gap_conn_active()) return;
    if(!backgroundScan) return;
    // A visible saved OBD has priority, but an absent one must not block HID.
    if(!retry || handle!=BLE_HS_CONN_HANDLE_NONE || (due && int32_t(now-due)<0) ||
       !obd_ble::recent(now,obdSeen.exchange(0))){
        ble_addr_t peer{};
        if(!handset::takePeer(peer,now)) return;
        stopMonitor();
        int rc=ble_gap_connect(own,&peer,4000,nullptr,handset::events,nullptr);
        if(rc){
            handset::connecting=false;
            handset::status(I18N_REMOTE_JOIN_FAIL,rc);
        }
        ESP_LOGI("MUZ","join MUZHTEN rc=%d suffix=%02X%02X",rc,peer.val[1],peer.val[0]);
        return;
    }
    stopMonitor();
    connectPeer(saved,true);
    // Allow four seconds for the attempt, then back off when out of range.
    due=now+4000+delaySeconds*1000;
    delaySeconds=delaySeconds<15?delaySeconds*2:30;
}
void ble_command(radio_op_t op,const radio_device_t &device){
    static bool initialized=false;
    if(op>=REMOTE_JOIN){
        if(enabled && synced) handset::command(op,device);
        return;
    }
    if(op==RADIO_DISABLE || op==RADIO_DROP || op==RADIO_FORGET){
        retry=false;
        manual={};
        Peer pending{};
        state.edit([&](auto &){pending=pendingSave;selected={};pendingSave={};});
        if(op==RADIO_FORGET){
            if(!persist(Peer{})){failed(ESP_FAIL);return;}
            saved={};
            state.edit([](auto &s){s.obd_saved=s.obd_save_failed=false;});
        }else if(pending.name[0]) remember(pending);
        if(op==RADIO_DISABLE) enabled=false;
        if(synced){
            if(!enabled) handset::cancel();
            stopMonitor();
            if(ble_gap_disc_active()) ble_gap_disc_cancel();
            state.edit([](auto &s){s.scanning=false;});
            if(!handset::connecting && ble_gap_conn_active()) ble_gap_conn_cancel();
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
        if(obd_ble::allowed(device.name)){
            saved=peerOf(device);
            remember(saved);
            retry=true;
            due=0;
            delaySeconds=2;
        }
        if(enabled) return;
        handset::restore();
        enabled=true;
        state.edit([](auto &s){s.enabled=s.busy=true;s.status=I18N_RAD_START;});
        if(!initialized){
            int rc=start();
            if(rc){enabled=false;state.edit([](auto &s){s.enabled=false;});failed(rc);return;}
            initialized=true;
        }else advertise();
        return;
    }
    if(!synced || !enabled || handsetBusy() || ble_gap_conn_active() || manual.name[0]) return;
    if(op==RADIO_SCAN){
        // One active discovery for both profiles. Keep live links and saved retries.
        stopMonitor();
        if(ble_gap_disc_active()) return;
        if(ble_gap_adv_active()) ble_gap_adv_stop();
        state.edit([](auto &s){
            s.count=s.remote.count=0;
            s.scanning=true;
            if(!s.connected) s.status=I18N_RAD_SEARCH;
        });
        ble_gap_disc_params p{};
        p.filter_duplicates=1;
        int rc=ble_gap_disc(own,4500,&p,event,nullptr);
        if(rc){
            state.edit([](auto &s){s.scanning=false;});
            advertise();failed(rc);
        }
    }else if(op==RADIO_JOIN || op==RADIO_RETRY){
        if(handle!=BLE_HS_CONN_HANDLE_NONE) return;
        stopMonitor();
        bool listed=op==RADIO_RETRY && obd_ble::allowed(saved.name);
        state.edit([&](auto &s){
            for(int i=0;i<s.count;i++)
                if(!s.scanning && !s.list[i].unsupported && !memcmp(s.list[i].address,device.address,7) && obd_ble::allowed(s.list[i].name))
                    listed=true;
        });
        if(!listed || (op==RADIO_JOIN && !obd_ble::allowed(device.name))){advertise();failed(BLE_HS_EINVAL);return;}
        // The list may have been open for minutes. Recheck the selected
        // address and current name before issuing any connection request.
        if(ble_gap_adv_active()) ble_gap_adv_stop();
        manual=op==RADIO_RETRY?saved:peerOf(device);
        manualDeadline=uint32_t(esp_timer_get_time()/1000)+4000;
        state.edit([](auto &s){s.busy=true;s.status=I18N_RAD_WAIT;});
    }
}
