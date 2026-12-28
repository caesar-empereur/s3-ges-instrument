#include "radar.h"
#include "../wireless/wifi-station.h"
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_timer.h"
#include "freertos/idf_additions.h"
#include <cmath>
#include <ctime>
#include <cstring>
#include <cstdlib>
#include <cstdio>

namespace radar {
namespace {
constexpr int caps=MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT;
constexpr size_t maxFeed=192*1024;
static uint32_t ms(){return esp_timer_get_time()/1000;}
static bool due(uint32_t now,uint32_t at){return (int32_t)(now-at)>=0;}
struct Request { bool active,gps; Point center; uint32_t generation; };
portMUX_TYPE lock=portMUX_INITIALIZER_UNLOCKED;
Request request{};
View shown{};
TaskHandle_t task;
Request current(){
    portENTER_CRITICAL(&lock);
    auto copy=request;
    portEXIT_CRITICAL(&lock);
    return copy;
}
void publish(const Request &r,const View &v){
    portENTER_CRITICAL(&lock);
    if(r.generation==request.generation) shown=v;
    portEXIT_CRITICAL(&lock);
}
struct Response { uint32_t retry; };
esp_err_t header(esp_http_client_event_t *e){
    if(e->event_id==HTTP_EVENT_ON_HEADER && !strcasecmp(e->header_key,"Retry-After")){
        unsigned long s=strtoul(e->header_value,nullptr,10);
        if(s && s<=86400) static_cast<Response*>(e->user_data)->retry=s*1000;
    }
    return ESP_OK;
}
int fetch(const char *url,char *buf,size_t limit,uint32_t generation,Response &response){
    esp_http_client_config_t cfg{};
    cfg.url=url;
    cfg.crt_bundle_attach=esp_crt_bundle_attach;
    cfg.timeout_ms=5500;
    cfg.disable_auto_redirect=true;
    cfg.buffer_size=4096;
    cfg.event_handler=header;
    cfg.user_data=&response;
    cfg.user_agent="S3-Drive/1.0 flight radar";
    auto c=esp_http_client_init(&cfg);
    if(!c) return 0;
    int result=0;
    esp_http_client_set_header(c,"Accept-Encoding","identity");
    if(esp_http_client_open(c,0)==ESP_OK){
        auto length=esp_http_client_fetch_headers(c);
        int status=esp_http_client_get_status_code(c);
        if(status==429) result=429;
        else if(status==200 && length>=0 && length<=(int64_t)limit){
            size_t n=0;
            auto start=ms();
            while(n<limit && ms()-start<9000 && current().generation==generation){
                int got=esp_http_client_read(c,buf+n,limit-n>4096?4096:limit-n);
                if(got<=0) break;
                n+=got;
                if(esp_http_client_is_complete_data_received(c)) break;
            }
            if(n && esp_http_client_is_complete_data_received(c)){
                buf[n]=0;
                result=200;
            }
        }
    }
    esp_http_client_cleanup(c);
    return result;
}
void worker(void*){
    uint32_t next=ms(),blocked=ms(),generation=0,ipUntil=ms(),earliest=ms();
    Point ip{};
    View v{};
    for(;;){
        ulTaskNotifyTake(pdTRUE,pdMS_TO_TICKS(500));
        auto r=current();
        if(!r.active) continue;
        auto now=ms();
        if(generation!=r.generation){
            generation=r.generation;
            v={};
            v.gps=r.gps;
            // Keep the query cooldown across page switches and intermittent GPS fixes.
            next=earliest;
            ipUntil=now;
        }
        if(!due(now,blocked)){ v.state=State::Limited; publish(r,v); continue; }
        if(time(nullptr)<1735689600){ v.state=State::Clock; publish(r,v); continue; }
        if(!due(now,next)) continue;
        bool refreshing=v.state==State::Ready && v.count>0;
        v={};
        v.gps=r.gps;
        v.center=r.center;
        next=now+30000;
        earliest=now+5000;
        Response response{};
        int status=0;
        char *buf=(char*)heap_caps_malloc(maxFeed+1,caps);
        if(buf && !r.gps && due(now,ipUntil)){
            v.state=State::Locating;
            publish(r,v);
            status=fetch("https://free.freeipapi.com/api/v1/json",buf,8192,generation,response);
            if(status==200 && locate(buf,ip)) ipUntil=ms()+15*60000;
        }
        if(!r.gps) v.center=ip;
        bool ok=false;
        if(buf && (r.gps || !due(ms(),ipUntil)) && current().generation==generation){
            v.state=State::Fetching;
            if(!refreshing) publish(r,v);
            // Only a coarse grid point is sent. Center the display on the actual fix.
            char url[128];
            snprintf(url,sizeof url,"https://api.adsb.lol/v2/lat/%.2f/lon/%.2f/dist/25",
                     roundf(v.center.lat*20)/20,roundf(v.center.lon*20)/20);
            response={};
            status=fetch(url,buf,maxFeed,generation,response);
            ok=status==200 && parse(buf,v,time(nullptr));
        }
        heap_caps_free(buf);
        v.stamp=ms();
        v.state=ok?State::Ready:State::Error;
        if(!ok) v.count=0;
        if(status==429){
            blocked=ms()+(response.retry?response.retry:900000);
            v.state=State::Limited;
        }
        publish(r,v);
    }
}
} // namespace

void update(bool visible,bool fix,float lat,float lon){
    static bool wasVisible;
    if(!visible && !wasVisible) return;
    wasVisible=visible;
    bool active=visible && wifi_station_has_ip();
    bool gps=active && fix && valid({lat,lon});
    if(active && !task && xTaskCreatePinnedToCoreWithCaps(worker,"flight",16384,nullptr,1,&task,0,caps)!=pdPASS){
        portENTER_CRITICAL(&lock);
        shown.state=State::Error;
        portEXIT_CRITICAL(&lock);
        return;
    }
    portENTER_CRITICAL(&lock);
    bool changed=request.active!=active || request.gps!=gps;
    request.active=active;
    request.gps=gps;
    request.center={lat,lon};
    if(changed){
        request.generation++;
        shown={};
        shown.gps=gps;
        shown.state=active?State::Fetching:State::Offline;
    }
    portEXIT_CRITICAL(&lock);
    if(changed && task) xTaskNotifyGive(task);
}
void snapshot(View &out){
    portENTER_CRITICAL(&lock);
    out=shown;
    Point center=request.center;
    portEXIT_CRITICAL(&lock);
    if(out.state==State::Ready && out.gps){
        float dx=remainderf(center.lon-out.center.lon,360)*111.32f*cosf(out.center.lat*0.017453293f);
        float dy=(center.lat-out.center.lat)*111.32f;
        for(int i=0;i<out.count;++i){
            out.planes[i].east-=dx;
            out.planes[i].north-=dy;
        }
        out.center=center;
    }
}
}
