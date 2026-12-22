#include "wifi-station.h"
#include "bluetooth.h"
#include "esp_wifi.h"
#include "esp_sntp.h"
#include "nvs.h"
#include "esp_netif.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include <atomic>
#include <cstring>

namespace {
static uint32_t radio_ms(){return esp_timer_get_time()/1000;}
RadioState wifi;
struct Request {
    bool ble;
    radio_op_t op;
    radio_device_t device;
    char password[64];
};
QueueHandle_t commands;
bool initialized, started;
std::atomic<uint32_t> deadline{0};
static void wipe(void *data, size_t n) {
    volatile unsigned char *p=(volatile unsigned char *)data;
    while(n--) *p++=0;
}
// One NVS value protects the previous working profile during a failed join.
struct Profile {
    char ssid[33];
    char password[64];
};
bool load_profile(Profile &p){
    nvs_handle_t h;
    if(nvs_open("station",NVS_READONLY,&h)!=ESP_OK) return false;
    size_t n=sizeof p;
    esp_err_t rc=nvs_get_blob(h,"last_v1",&p,&n);
    nvs_close(h);
    return rc==ESP_OK && n==sizeof p && p.ssid[0] && !p.ssid[32] && !p.password[63];
}
std::atomic<bool> save_pending{false};
void store_profile(){
    // Run flash writes on the wireless worker, not the IP event loop.
    wifi_config_t cfg{};
    if(esp_wifi_get_config(WIFI_IF_STA,&cfg)!=ESP_OK) return;
    Profile p{},old{};
    memcpy(p.ssid,cfg.sta.ssid,32);
    memcpy(p.password,cfg.sta.password,63);
    wipe(&cfg,sizeof cfg);
    bool accepted=false;
    wifi.edit([&](auto &s){accepted=s.connected && !strcmp(p.ssid,s.peer);});
    if(accepted && (!load_profile(old) || memcmp(&old,&p,sizeof p))){
        nvs_handle_t h;
        esp_err_t rc=nvs_open("station",NVS_READWRITE,&h);
        if(rc==ESP_OK){
            rc=nvs_set_blob(h,"last_v1",&p,sizeof p);
            if(rc==ESP_OK) rc=nvs_commit(h);
            nvs_close(h);
        }
        ESP_LOGI("wireless","save profile: %s",esp_err_to_name(rc));
    }
    wipe(&p,sizeof p);
    wipe(&old,sizeof old);
}
constexpr uint32_t dma_caps=MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;

static i18n_text_id_t disconnect_status(uint8_t reason, bool was_online, size_t largest_dma) {
    // A small block is a warning, not proof of the cause. Limit this hint
    // to stages that require allocating management frames.
    if(!was_online && largest_dma < 512 &&
       (reason==WIFI_REASON_AUTH_EXPIRE || reason==WIFI_REASON_ASSOC_EXPIRE ||
        reason==WIFI_REASON_NO_AP_FOUND || reason==WIFI_REASON_ASSOC_FAIL))
        return I18N_WIFI_DMA_LOW;
    switch(reason) {
        case WIFI_REASON_NO_AP_FOUND: return I18N_WIFI_NO_AP;
        case WIFI_REASON_NO_AP_FOUND_W_COMPATIBLE_SECURITY:
        case WIFI_REASON_NO_AP_FOUND_IN_AUTHMODE_THRESHOLD: return I18N_RAD_UNSUPPORTED;
        case WIFI_REASON_NO_AP_FOUND_IN_RSSI_THRESHOLD:
        case WIFI_REASON_BEACON_TIMEOUT: return I18N_WIFI_SIGNAL;
        case WIFI_REASON_AUTH_EXPIRE: return I18N_WIFI_AUTH_TIMEOUT;
        case WIFI_REASON_AUTH_FAIL: return I18N_WIFI_AUTH_FAILED;
        case WIFI_REASON_ASSOC_EXPIRE: return I18N_WIFI_ASSOC_TIMEOUT;
        case WIFI_REASON_ASSOC_FAIL: return I18N_WIFI_ASSOC_FAILED;
        case WIFI_REASON_ASSOC_TOOMANY: return I18N_WIFI_FULL;
        case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT:
        case WIFI_REASON_HANDSHAKE_TIMEOUT: return I18N_WIFI_HANDSHAKE;
        default: return was_online ? I18N_WIFI_LOST : I18N_WIFI_FAILED;
    }
}

void wifi_event(void *, esp_event_base_t base, int32_t id, void *arg) {
    if(base==WIFI_EVENT && id==WIFI_EVENT_STA_CONNECTED) {
        wifi.edit([](auto &s){
            if(s.busy && s.peer[0]) s.status=I18N_WIFI_DHCP;
        });
    } else if(base==IP_EVENT && id==IP_EVENT_STA_GOT_IP) {
        auto *e=(ip_event_got_ip_t *)arg;
        // The dashboard clock also needs time before the map is opened.
        if(!esp_sntp_enabled()){
            esp_sntp_setoperatingmode(SNTP_OPMODE_POLL);
            esp_sntp_setservername(0,"ntp.aliyun.com");
            esp_sntp_init();
        }
        deadline=0;
        wifi.edit([&](auto &s){
            if(!s.enabled || !s.peer[0]) return;
            snprintf(s.ip,sizeof s.ip,IPSTR,IP2STR(&e->ip_info.ip));
            s.connected=true;
            s.busy=false;
            s.status=I18N_RAD_ONLINE;
        });
        ESP_LOGI("wireless","Wi-Fi obtained IP, DMA free=%u largest=%u",
                 (unsigned)heap_caps_get_free_size(dma_caps),
                 (unsigned)heap_caps_get_largest_free_block(dma_caps));
        save_pending=true;
    } else if(base==WIFI_EVENT && id==WIFI_EVENT_STA_DISCONNECTED) {
        auto *e=(wifi_event_sta_disconnected_t *)arg;
        const size_t largest=heap_caps_get_largest_free_block(dma_caps);
        wifi.edit([&](auto &s){
            if(!s.enabled || !s.peer[0]) return;
            deadline=0;
            s.wifi_reason=e->reason;
            s.status=disconnect_status(e->reason,s.connected,largest);
            s.ip[0]=s.peer[0]=0;
            s.connected=s.busy=false;
        });
        ESP_LOGW("wireless","Wi-Fi disconnected reason=%u DMA free=%u largest=%u",
                 e->reason,(unsigned)heap_caps_get_free_size(dma_caps),(unsigned)largest);
    }
}
esp_err_t init_wifi() {
    if(initialized) return ESP_OK;
    static esp_netif_t *netif;
    if(!netif) {
        esp_err_t rc=esp_netif_init();
        if(rc!=ESP_OK && rc!=ESP_ERR_INVALID_STATE) return rc;
        rc=esp_event_loop_create_default();
        if(rc!=ESP_OK && rc!=ESP_ERR_INVALID_STATE) return rc;
        netif=esp_netif_create_default_wifi_sta();
        if(!netif) return ESP_ERR_NO_MEM;
    }
    wifi_init_config_t cfg=WIFI_INIT_CONFIG_DEFAULT();
    cfg.nvs_enable=0;
    esp_err_t rc=esp_wifi_init(&cfg);
    if(rc!=ESP_OK) return rc;
    rc=esp_wifi_set_storage(WIFI_STORAGE_RAM);
    if(rc==ESP_OK) rc=esp_wifi_set_mode(WIFI_MODE_STA);
    if(rc==ESP_OK) rc=esp_event_handler_register(WIFI_EVENT,WIFI_EVENT_STA_CONNECTED,wifi_event,nullptr);
    if(rc==ESP_OK) rc=esp_event_handler_register(WIFI_EVENT,WIFI_EVENT_STA_DISCONNECTED,wifi_event,nullptr);
    if(rc==ESP_OK) rc=esp_event_handler_register(IP_EVENT,IP_EVENT_STA_GOT_IP,wifi_event,nullptr);
    if(rc!=ESP_OK) {
        esp_event_handler_unregister(WIFI_EVENT,WIFI_EVENT_STA_CONNECTED,wifi_event);
        esp_event_handler_unregister(WIFI_EVENT,WIFI_EVENT_STA_DISCONNECTED,wifi_event);
        esp_wifi_deinit();
        return rc;
    }
    initialized=true;
    return ESP_OK;
}
esp_err_t scan_wifi() {
    wifi.edit([](auto &s){s.status=I18N_RAD_SEARCH;s.busy=true;s.count=0;});
    esp_err_t rc=esp_wifi_scan_start(nullptr,true);
    if(rc!=ESP_OK) return rc;
    uint16_t n=RADIO_MAX;
    auto *records=(wifi_ap_record_t*)heap_caps_calloc(n,sizeof(wifi_ap_record_t),MALLOC_CAP_SPIRAM);
    if(!records){esp_wifi_clear_ap_list();return ESP_ERR_NO_MEM;}
    rc=esp_wifi_scan_get_ap_records(&n,records);
    if(rc==ESP_OK) wifi.edit([&](auto &s){
        for(int i=0;i<n;i++) {
            auto &ap=records[i];
            const char *name=(const char *)ap.ssid;
            if(!*name) continue;
            bool duplicate=false;
            for(int j=0;j<s.count;j++) if(!strcmp(name,s.list[j].name)) duplicate=true;
            if(duplicate) continue;
            auto &item=s.list[s.count++];
            strlcpy(item.name,name,sizeof item.name);
            item.rssi=ap.rssi;
            item.secure=ap.authmode!=WIFI_AUTH_OPEN;
            item.unsupported=item.secure && ap.authmode!=WIFI_AUTH_WPA_PSK &&
                ap.authmode!=WIFI_AUTH_WPA2_PSK && ap.authmode!=WIFI_AUTH_WPA_WPA2_PSK &&
                ap.authmode!=WIFI_AUTH_WPA3_PSK && ap.authmode!=WIFI_AUTH_WPA2_WPA3_PSK;
        }
        s.busy=false;
        s.status=s.connected?I18N_RAD_ONLINE:(s.count?I18N_RAD_READY:I18N_RAD_EMPTY);
        ESP_LOGI("wireless","Wi-Fi scan: %d networks",s.count);
    });
    free(records);
    return rc;
}
esp_err_t run_wifi(const Request &r) {
    wifi.edit([](auto &s){s.wifi_reason=0;});
    if(r.op==RADIO_DISABLE || r.op==RADIO_DROP) {
        deadline=0;
        if(started) {
            esp_wifi_disconnect();
            wifi_config_t blank{};
            esp_wifi_set_config(WIFI_IF_STA,&blank);
            if(r.op==RADIO_DISABLE) {
                esp_err_t rc=esp_wifi_stop();
                if(rc!=ESP_OK) return rc;
                started=false;
            }
        }
        wifi.edit([](auto &s){
            s.connected=s.busy=false;
            s.ip[0]=s.peer[0]=0;
            s.enabled=started;
            s.status=started?I18N_RAD_READY:I18N_RAD_OFF;
            if(!started) s.count=0;
        });
        return ESP_OK;
    }
    esp_err_t rc=init_wifi();
    if(rc!=ESP_OK) return rc;
    if(!started) {
        rc=esp_wifi_start();
        if(rc!=ESP_OK) return rc;
        started=true;
        wifi.edit([](auto &s){s.enabled=true;});
    }
    if(r.op!=RADIO_JOIN) return scan_wifi();
    wifi_config_t cfg{};
    memcpy(cfg.sta.ssid,r.device.name,strnlen(r.device.name,32));
    strlcpy((char *)cfg.sta.password,r.password,sizeof cfg.sta.password);
    cfg.sta.threshold.authmode=r.device.secure?WIFI_AUTH_WPA_PSK:WIFI_AUTH_OPEN;
    cfg.sta.sae_pwe_h2e=WPA3_SAE_PWE_BOTH;
    wifi.edit([&](auto &s){
        s.connected=false;s.busy=true;s.status=I18N_RAD_WAIT;
        s.ip[0]=0;
        strlcpy(s.peer,r.device.name,sizeof s.peer);
    });
    rc=esp_wifi_set_config(WIFI_IF_STA,&cfg);
    wipe(&cfg,sizeof cfg);
    if(rc==ESP_OK) {
        deadline=radio_ms()+20000;
        rc=esp_wifi_connect();
    }
    return rc;
}
void worker(void *) {
    Request *packet=nullptr;
    for(;;) {
        const unsigned waitMs=ble_monitor_pending()?40:(deadline.load()?200:1000);
        bool have_packet=xQueueReceive(commands,&packet,pdMS_TO_TICKS(waitMs))==pdTRUE;
        if(save_pending.exchange(false)) store_profile();
        if(have_packet) {
            auto &req=*packet;
            ESP_LOGI("wireless","%s op=%d internal=%u",req.ble?"BLE":"Wi-Fi",req.op,
                     (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
            if(req.ble) ble_command(req.op,req.device);
            else {
                esp_err_t rc=run_wifi(req);
                if(rc!=ESP_OK) {
                    deadline=0;
                    ESP_LOGE("wireless","Wi-Fi: %s",esp_err_to_name(rc));
                    wifi.edit([&](auto &s){
                        s.busy=false;
                        if(!s.connected) s.peer[0]=0;
                        s.status=rc==ESP_ERR_NO_MEM ? I18N_WIFI_NO_MEM :
                                 !started ? I18N_WIFI_INIT_FAILED :
                                 req.op==RADIO_SCAN || req.op==RADIO_ENABLE ? I18N_WIFI_SCAN_FAILED :
                                 I18N_WIFI_FAILED;
                    });
                }
            }
            wipe(packet,sizeof *packet);
            free(packet);
            ESP_LOGI("wireless","complete internal=%u largest=%u stack=%u",
                     (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                     (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
                     (unsigned)uxTaskGetStackHighWaterMark(nullptr));
        }
        ble_tick();
        auto end=deadline.load();
        if(end && (int32_t)(radio_ms()-end)>0){
            bool expired=false;
            wifi.edit([&](auto &s){
                if(!s.busy || !s.peer[0] || !deadline.compare_exchange_strong(end,0)) return;
                s.status=s.status==I18N_WIFI_DHCP ? I18N_WIFI_DHCP_TIMEOUT : I18N_WIFI_TIMEOUT;
                s.busy=false;
                s.peer[0]=0; // Ignore the disconnect generated by this timeout.
                expired=true;
            });
            if(expired) esp_wifi_disconnect();
        }
    }
}
}
void radio_read(bool ble,radio_state_t *out) {
    if(ble) ble_snapshot(out);
    else wifi.read(out);
}
bool radio_submit(bool ble,radio_op_t op,const radio_device_t *device,const char *password) {
    if(!commands) {
        ESP_LOGI("wireless","task start internal=%u largest=%u",
                 (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                 (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
        commands=xQueueCreate(3,sizeof(Request *));
        if(!commands) return false;
        if(xTaskCreate(worker,"wireless",6144,nullptr,3,nullptr)!=pdPASS){
            vQueueDelete(commands);commands=nullptr;return false;
        }
    }
    // Only a pointer passes through the queue, so old queue slots retain no passwords.
    auto *packet=(Request *)calloc(1,sizeof(Request));
    if(!packet) return false;
    packet->ble=ble;
    packet->op=op;
    if(device) packet->device=*device;
    if(password) strlcpy(packet->password,password,sizeof packet->password);
    if(xQueueSend(commands,&packet,0)==pdTRUE) return true;
    wipe(packet,sizeof *packet);
    free(packet);
    return false;
}

bool wifi_station_has_ip(){
    bool ready=false;
    wifi.edit([&](auto &s){ready=s.connected && s.ip[0];});
    return ready;
}

void wifi_station_restore(){
    Profile p{};
    if(load_profile(p)){
        radio_device_t device{};
        strlcpy(device.name,p.ssid,sizeof device.name);
        device.secure=p.password[0]!=0;
        ESP_LOGI("wireless","restoring last working profile");
        if(!radio_submit(false,RADIO_JOIN,&device,p.password))
            ESP_LOGW("wireless","profile enqueue failed");
    }
    wipe(&p,sizeof p);
}
