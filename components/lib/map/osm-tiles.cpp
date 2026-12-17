#include "osm-tiles.h"
#include "map-sd.h"
#include "../wireless/wifi-station.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_sntp.h"
#include "esp_timer.h"
#include "freertos/idf_additions.h"
#include <png.h>
#include <atomic>
#include <cerrno>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <sys/stat.h>
#include <unistd.h>
#include <fcntl.h>

namespace {
constexpr char TAG[]="osm";
constexpr char directory[]="/sdcard/osm-cache";
constexpr size_t max_png=256*1024;
constexpr uint32_t lifetime=7*24*60*60;
constexpr int edge=256;
constexpr int caps=MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT;
uint32_t ms(){return esp_timer_get_time()/1000;}

// A separate, bounded four-way cache. The full XYZ key is checked even on
// hash collisions. Expiry uses UTC, independent of FAT timezone settings.
struct Header {
    char magic[8], key[28];
    uint32_t saved, size;
    char etag[96], modified[64];
};
struct Cache {
    char victim[80]{};
    Header previous{};
    bool read(const char *key,uint8_t *buf,size_t &n){
        if(!map_sd_is_mounted()) return false;
        uint32_t hash=2166136261u;
        for(const char *c=key;*c;c++) hash=(hash^uint8_t(*c))*16777619u;
        uint32_t oldest=UINT32_MAX;
        const auto now=time(nullptr);
        for(int i=0;i<4;++i){
            char path[80];
            snprintf(path,sizeof path,"%s/h%03u.osm",directory,(unsigned)((hash%128)*4+i));
            FILE *f=fopen(path,"rb");
            if(!f){
                if(errno==ENOENT && oldest){strlcpy(victim,path,sizeof victim);oldest=0;}
                continue;
            }
            Header h{};
            bool owned=fread(&h,1,sizeof h,f)==sizeof h && !memcmp(h.magic,"S3HOTv1",8);
            if(owned && h.saved<oldest){strlcpy(victim,path,sizeof victim);oldest=h.saved;}
            if(owned && !strncmp(h.key,key,sizeof h.key)){
                strlcpy(victim,path,sizeof victim);
                bool valid=h.size>0 && h.size<=max_png &&
                           fread(buf,1,h.size,f)==h.size;
                fclose(f);
                if(valid){ n=h.size; previous=h; }
                return valid && now<(int64_t)h.saved+lifetime;
            }
            fclose(f);
        }
        return false;
    }
    void write(const char *key,const uint8_t *buf,size_t n){
        if(!map_sd_is_mounted()) return;
        if(!victim[0]){ESP_LOGW(TAG,"No writable cache slot");return;}
        if(mkdir(directory,0755)!=0 && errno!=EEXIST){ESP_LOGW(TAG,"cache dir errno=%d",errno);return;}
        char tmp[88];
        snprintf(tmp,sizeof tmp,"%s.part",victim);
        int fd=open(tmp,O_WRONLY|O_CREAT|O_EXCL,0644);
        if(fd<0){ESP_LOGW(TAG,"cache temp errno=%d",errno);return;}
        Header h=previous;
        memcpy(h.magic,"S3HOTv1",8);
        strlcpy(h.key,key,sizeof h.key);
        h.saved=time(nullptr);
        h.size=n;
        bool ok=::write(fd,&h,sizeof h)==sizeof h && ::write(fd,buf,n)==(ssize_t)n;
        if(close(fd)!=0) ok=false;
        if(ok){
            unlink(victim);
            if(rename(tmp,victim)==0){ESP_LOGI(TAG,"Cache saved");return;}
        }
        unlink(tmp);
        ESP_LOGW(TAG,"Cache write failed");
    }
};

uint16_t *decode(const uint8_t *data,size_t n){
    png_image image{};
    image.version=PNG_IMAGE_VERSION;
    uint16_t *pixels=nullptr;
    if(png_image_begin_read_from_memory(&image,data,n) && image.width==edge && image.height==edge){
        image.format=PNG_FORMAT_RGB;
        auto *rgb=(uint8_t *)heap_caps_malloc(edge*edge*3,caps);
        png_color white{255,255,255};
        if(rgb && png_image_finish_read(&image,&white,rgb,0,nullptr)){
            // Pack in place; LVGL expects native-endian RGB565.
            pixels=(uint16_t *)rgb;
            for(int i=0;i<edge*edge;i++){
                const auto *p=rgb+3*i;
                pixels[i]=((p[0]&248)<<8)|((p[1]&252)<<3)|(p[2]>>3);
            }
        }else free(rgb);
    }
    png_image_free(&image);
    if(pixels){
        auto *smaller=(uint16_t*)heap_caps_realloc(pixels,edge*edge*2,caps);
        if(smaller) pixels=smaller;
    }
    return pixels;
}

std::atomic<uint32_t> retry_at{0};
// Admission control runs solely on the UI thread. Two workers can overlap
// network latency, but starts are spaced and the SD worker remains independent.
uint32_t next_start;
enum Phase { Idle, Running, Complete };
struct Lane {
    std::atomic<Phase> phase{Idle};
    TaskHandle_t task{};
    char requested[28]{};
    uint16_t *result{};
    bool disk_hit{};
    esp_http_client_handle_t client{};
    Header response{};
    void close_client(){
        if(client){esp_http_client_cleanup(client);client=nullptr;}
    }
    bool download(const char *key,uint8_t *buf,size_t &n,Header &old);
    void run();
};
Lane lanes[2];
bool clock_ready(){
    if(time(nullptr)>1735689600) return true;
    if(!esp_sntp_enabled()){
        esp_sntp_setoperatingmode(SNTP_OPMODE_POLL);
        esp_sntp_setservername(0,"ntp.aliyun.com");
        esp_sntp_init();
    }
    return false;
}
// Header values from removable media are untrusted.
static bool valid_field(const char *s,size_t size){
    if(!*s || !memchr(s,0,size)) return false;
    for(;*s;s++) if((unsigned char)*s<32 || *s==127) return false;
    return true;
}
static esp_err_t headers(esp_http_client_event_t *e){
    if(e->event_id==HTTP_EVENT_ON_HEADER && e->header_key && e->header_value){
        auto &response=*static_cast<Header*>(e->user_data);
        if(!strcasecmp(e->header_key,"ETag"))
            strlcpy(response.etag,e->header_value,sizeof response.etag);
        if(!strcasecmp(e->header_key,"Last-Modified"))
            strlcpy(response.modified,e->header_value,sizeof response.modified);
    }
    return ESP_OK;
}
bool Lane::download(const char *key,uint8_t *buf,size_t &n,Header &old){
    if(!clock_ready()){
        retry_at=ms()+3000;
        ESP_LOGI(TAG,"Waiting for network time before HTTPS");
        return false;
    }
    char url[100];
    snprintf(url,sizeof url,"https://a.tile.openstreetmap.fr/hot/%s.png",key);
    if(!client){
        esp_http_client_config_t cfg{};
        cfg.url=url;
        cfg.event_handler=headers;
        cfg.user_data=&response;
        cfg.crt_bundle_attach=esp_crt_bundle_attach;
        cfg.timeout_ms=8000;
        cfg.disable_auto_redirect=true;
        cfg.buffer_size=4096;
        cfg.user_agent="S3-Ges-Instrument/1.0 (Waveshare ESP32-S3; interactive map)";
        client=esp_http_client_init(&cfg);
    }else if(esp_http_client_set_url(client,url)!=ESP_OK) close_client();
    if(!client) return false;
    response={};
    esp_http_client_delete_header(client,"If-None-Match");
    esp_http_client_delete_header(client,"If-Modified-Since");
    if(n && valid_field(old.etag,sizeof old.etag))
        esp_http_client_set_header(client,"If-None-Match",old.etag);
    if(n && valid_field(old.modified,sizeof old.modified))
        esp_http_client_set_header(client,"If-Modified-Since",old.modified);
    if(!osm_wifi_ready() || esp_http_client_open(client,0)!=ESP_OK) return false;
    auto length=esp_http_client_fetch_headers(client);
    int status=esp_http_client_get_status_code(client);
    if(status==304 && n) return true;
    if(status!=200 || length<0 || length>(int64_t)max_png){
        ESP_LOGW(TAG,"HTTP status=%d",status);
        if(status==403 || status==429) retry_at=ms()+15*60000;
        return false;
    }
    old=response;
    n=0;
    uint32_t start=ms();
    while(n<max_png && ms()-start<10000 && (!n || !esp_http_client_is_complete_data_received(client))){
        int got=esp_http_client_read(client,(char*)buf+n,max_png-n>4096?4096:max_png-n);
        if(got<=0) break;
        n+=got;
    }
    return n && esp_http_client_is_complete_data_received(client);
}

void worker(void *arg){
    static_cast<Lane*>(arg)->run();
}
void Lane::run(){
    for(;;){
        if(!ulTaskNotifyTake(pdTRUE,pdMS_TO_TICKS(12000))){close_client();continue;}
        if(phase.load()!=Running) continue;
        size_t n=0;
        Cache cache;
        auto *buf=(uint8_t*)heap_caps_malloc(max_png,caps);
        result=nullptr;
        if(buf && cache.read(requested,buf,n)){
            result=decode(buf,n);
            if(!result) n=0;
        }
        disk_hit=result!=nullptr;
        if(buf && !result && osm_wifi_ready() && !osm_backoff()){
            if(download(requested,buf,n,cache.previous)) result=decode(buf,n);
            if(result){
                cache.write(requested,buf,n);
            }else{
                close_client();
                if(!osm_backoff()) retry_at=ms()+30000;
            }
        }
        free(buf);
        if(result) ESP_LOGI(TAG,"%s bytes=%u stack=%u",disk_hit?"cache":"HTTPS OK",
                 (unsigned)n,(unsigned)uxTaskGetStackHighWaterMark(nullptr));
        phase.store(Complete);
    }
}
}
bool osm_wifi_ready(){return wifi_station_has_ip();}
bool osm_active(const char *key){
    for(auto &lane:lanes)
        if(lane.phase.load()!=Idle && !strcmp(lane.requested,key)) return true;
    return false;
}
// Run on the SD worker so a slow HTTPS connection never blocks a cache hit.
bool osm_cached(const char *key,uint16_t **pixels){
    if(!map_sd_is_mounted()) return false;
    Cache cache;
    size_t n=0;
    auto *buf=(uint8_t*)heap_caps_malloc(max_png,caps);
    *pixels=nullptr;
    if(buf && cache.read(key,buf,n)) *pixels=decode(buf,n);
    free(buf);
    return *pixels!=nullptr;
}
bool osm_backoff(){
    const uint32_t t=retry_at.load();
    return t && (int32_t)(t-ms())>0;
}
bool osm_request(const char *key){
    if(!osm_wifi_ready() || osm_active(key) || osm_backoff()) return false;
    if(next_start && (int32_t)(ms()-next_start)<0) return false;
    if(!clock_ready()){retry_at=ms()+1000;return false;}
    for(auto &lane:lanes){
        if(lane.phase.load()!=Idle) continue;
        if(!lane.task && xTaskCreatePinnedToCoreWithCaps(worker,"osm",24576,&lane,1,&lane.task,0,caps)!=pdPASS){
            lane.task=nullptr;
            return false;
        }
        strlcpy(lane.requested,key,sizeof lane.requested);
        lane.phase.store(Running);
        next_start=ms()+500;
        xTaskNotifyGive(lane.task);
        return true;
    }
    return false;
}
bool osm_take(char *key,uint16_t **pixels,bool *cached){
    for(auto &lane:lanes){
        if(lane.phase.load()!=Complete) continue;
        strlcpy(key,lane.requested,sizeof lane.requested);
        *pixels=lane.result;
        *cached=lane.disk_hit;
        lane.result=nullptr;
        lane.phase.store(Idle);
        return true;
    }
    return false;
}
bool osm_complete(){
    for(auto &lane:lanes) if(lane.phase.load()==Complete) return true;
    return false;
}
