#include "beeper.h"
#include "voice-decode.h"
#include "../i18n/i18n.h"
#include "bsp/esp-bsp.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include <math.h>
#include <string.h>

#include "../resources.h"
static esp_codec_dev_handle_t speaker;
static TaskHandle_t worker;
static portMUX_TYPE lock=portMUX_INITIALIZER_UNLOCKED;

// Only the audio task touches the codec. The UI publishes current conditions,
// so a stale alarm can never sit in a queue behind a long announcement.
typedef struct {
    bool enabled,click,tick,english;
    uint8_t volume;
    int page;
    voice_id_t system,map,fix;
    alert_t alarm;
    uint32_t changed;
} requests_t;
static requests_t req;

bool beeper_ready(void){return worker!=NULL;}
void beeper_set_enabled(bool on){
    portENTER_CRITICAL(&lock);
    req.enabled=on;
    if(!on){req.system=req.map=req.fix=VOICE_NONE;req.click=req.tick=false;}
    portEXIT_CRITICAL(&lock);
}
void beeper_set_volume(uint8_t v){
    portENTER_CRITICAL(&lock);
    req.volume=v>100?100:v;
    portEXIT_CRITICAL(&lock);
}
void beeper_play_click(void){
    portENTER_CRITICAL(&lock);
    req.click=req.enabled && req.volume;
    portEXIT_CRITICAL(&lock);
}
void beeper_menu_tick(void){
    // Coalesce changes within one audio block. Never queue a tail of ticks.
    portENTER_CRITICAL(&lock);
    req.tick=req.enabled && req.volume && req.page==0;
    portEXIT_CRITICAL(&lock);
}
void beeper_system(voice_id_t id){
    bool en=i18n_get_language()==I18N_LANGUAGE_EN;
    portENTER_CRITICAL(&lock);
    req.english=en;
    if(req.enabled && req.volume && (req.system!=VOICE_OFF || !id)){
        req.system=id;
        ++req.changed;
    }
    portEXIT_CRITICAL(&lock);
}
void beeper_cancel_power(bool shutdown){
    portENTER_CRITICAL(&lock);
    if(shutdown ? req.system==VOICE_OFF : (req.system==VOICE_POWER || req.system==VOICE_CHARGE))
        req.system=VOICE_NONE;
    portEXIT_CRITICAL(&lock);
}
void beeper_page(int page,alert_t warning,voice_id_t prompt,bool fix){
    bool en=i18n_get_language()==I18N_LANGUAGE_EN;
    portENTER_CRITICAL(&lock);
    if(page!=req.page) req.map=req.fix=VOICE_NONE;
    req.page=page;
    if(page!=0) req.tick=false;
    req.english=en;
    req.alarm=warning;
    if(fix) req.fix=VOICE_NONE;
    if(req.enabled && req.volume && prompt){
        if(prompt==VOICE_NOFIX) req.fix=prompt;
        else req.map=prompt;
    }
    portEXIT_CRITICAL(&lock);
}

static voice_reader_t clip(voice_id_t id,bool english){
    const uint8_t *p=resource_voices();
    if(!p) return (voice_reader_t){0};
    const uint8_t *voices_end=p+resource_voice_size();
    int target=(id-1)*2+english;
    for(int i=0;voices_end-p>=2;i++){
        unsigned bytes=p[0]+256u*p[1];
        p+=2;
        if(!bytes || bytes>(unsigned)(voices_end-p)) break;
        if(i==target) return (voice_reader_t){.src=p,.length=bytes*2};
        p+=bytes;
    }
    ESP_LOGE("voice","Missing phrase %d",id);
    return (voice_reader_t){0};
}

// Ten milliseconds per block, with a short attack and release on each pulse.
static void pulse(int16_t *mono,int hz,int ms,int length,int gain){
    if(ms<0 || ms>=length) return;
    for(int j=0;j<160;j++){
        int t=ms*16+j;
        int edge=t<length*16-t?t:length*16-t;
        float amp=edge<48?edge/48.f:1.f;
        mono[j]+=(int)(amp*gain*sinf(6.2831853f*hz*t/16000.f));
    }
}
static void drop(int16_t *mono,int ms){
    if(ms<0 || ms>=250) return;
    for(int j=0;j<160;j++){
        float t=(ms*16+j)/16000.f;
        float phase=6.2831853f*t*(520+3800*t);
        mono[j]=(int)(6200*(1-4*t)*(1-4*t)*sinf(phase));
    }
}
// One 10 ms block at 16 kHz. A sharp strike and a quieter, lower rebound.
static void menu_tick(int16_t *mono){
    for(int j=0;j<160;j++){
        float t=j/16000.f;
        float a=1.f-j/160.f;
        float sample=a*a*a*(4500.f*sinf(6.2831853f*2050*t)+
                             2600.f*sinf(6.2831853f*3470*t));
        if(j>=48) sample+=4300.f*a*a*sinf(6.2831853f*1080*(j-48)/16000.f);
        mono[j]=(int16_t)sample;
    }
}
static void audio_worker(void *unused){
    int16_t mono[160],pcm[320];
    int volume=-1,last_page=-1,ms=0,tail=-1,last_pulse=0,click_left=0;
    voice_id_t current=VOICE_NONE;
    voice_reader_t reader={0};
    uint32_t serial=0;
    bool playing=false;
    int tone_ms=0,tone_hz=0;
    for(;;){
        portENTER_CRITICAL(&lock);
        requests_t r=req;
        req.click=req.tick=false;
        portEXIT_CRITICAL(&lock);
        bool alarm=!r.system && r.alarm.id;
        voice_id_t id=r.system?r.system:alarm?r.alarm.id:r.map?r.map:r.fix;
        if(!r.enabled || !r.volume) id=VOICE_NONE;
        if(id!=current || serial!=r.changed || (!r.system && last_page!=r.page)){
            current=id;
            last_page=r.page;
            serial=r.changed;
            ms=0;
            tail=-1;
            last_pulse=0;
            reader=(voice_reader_t){0};
        }
        if(r.click) click_left=40;
        if(id || !r.enabled || !r.volume) click_left=0;
        bool tick=r.tick && r.enabled && r.volume && !id && !click_left;
        if(!id && !click_left && !playing && !tick){
            vTaskDelay(pdMS_TO_TICKS(10));
            continue;
        }
        if(volume!=r.volume){
            volume=r.volume;
            esp_codec_dev_set_out_vol(speaker,volume);
        }
        memset(mono,0,sizeof mono);
        bool plug=id==VOICE_POWER || id==VOICE_CHARGE;
        int lead=plug?260:alarm?180:0;
        bool done=false;
        playing=id || click_left || tick;
        if(id){
            if(ms==lead || (alarm && ms>lead && (ms-lead)%8000==0)){
                bool english=voice_uses_english(id,r.english);
                reader=clip(id,english);
                ESP_LOGI("voice","page=%d phrase=%d lang=%s level=%u",r.page,id,english?"EN":"ZH",r.alarm.level);
            }
            if(reader.n<reader.length) voice_frame(&reader,mono);
            else if(ms>=lead && !alarm){
                if(tail<0) tail=ms;
                int t=ms-tail;
                if(plug) drop(mono,t-50);
                if(id==VOICE_READY){
                    pulse(mono,1200,t-90,80,3800);
                    pulse(mono,1800,t-220,90,3800);
                }
                done=t>=(plug?310:id==VOICE_READY?320:20);
            }
            if(plug){
                pulse(mono,1250,ms,70,3600);
                pulse(mono,1650,ms-130,70,3600);
            }
            if(alarm){
                int period=r.alarm.period_ms;
                if(ms==0 || ms-last_pulse>=period){
                    last_pulse=ms;
                    // Latch each pulse so a moving sensor cannot change pitch mid-wave.
                    tone_ms=pulse_duration(period);
                    tone_hz=1250+220*(r.alarm.level>5?5:r.alarm.level);
                }
                pulse(mono,tone_hz,ms-last_pulse,tone_ms,reader.n<reader.length?1800:3800);
            }
        } else if(click_left){
            pulse(mono,1800,40-click_left,40,3500);
            click_left-=10;
        } else if(tick){
            menu_tick(mono);
        }
        for(int j=0;j<160;j++) pcm[2*j]=pcm[2*j+1]=mono[j];
        if(esp_codec_dev_write(speaker,pcm,sizeof pcm)!=0){
            ESP_LOGW("voice","Codec write failed");
            vTaskDelay(pdMS_TO_TICKS(10));
        }
        ms+=10;
        // Keep elapsed time bounded while retaining the 8 s reminder phase.
        if(ms>=24000 && alarm){
            ms-=8000;
            last_pulse-=8000;
        }
        if(done || !r.volume){
            portENTER_CRITICAL(&lock);
            if(req.changed==r.changed && req.system==r.system) req.system=VOICE_NONE;
            if(req.page==r.page && !r.system){
                if(req.map==id) req.map=VOICE_NONE;
                if(req.fix==id) req.fix=VOICE_NONE;
            }
            portEXIT_CRITICAL(&lock);
        }
    }
}

void beeper_init(void){
    speaker=bsp_audio_codec_speaker_init();
    esp_codec_dev_sample_info_t info={.bits_per_sample=16,.channel=2,.sample_rate=16000};
    if(!speaker || esp_codec_dev_open(speaker,&info)!=0) return;
    if(xTaskCreate(audio_worker,"tones",5120,NULL,2,&worker)!=pdPASS) worker=NULL;
}
