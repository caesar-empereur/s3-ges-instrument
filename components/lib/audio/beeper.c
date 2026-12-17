#include "beeper.h"
#include "bsp/esp-bsp.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include <math.h>
#include <string.h>
typedef struct {uint32_t hz,ms; bool (*active)(void);} tone_t;
static QueueHandle_t tones;
static esp_codec_dev_handle_t speaker;
static volatile bool enabled;
static volatile uint8_t volume;

static void audio_worker(void *unused)
{
    int16_t pcm[320];
    tone_t t;
    while(xQueueReceive(tones,&t,portMAX_DELAY)){
        if(!enabled || !volume) continue;
        esp_codec_dev_set_out_vol(speaker,volume);
        float phase=0;
        for(unsigned i=0;i<t.ms && enabled && (!t.active || t.active());i+=10){
            for(int j=0;j<160;j++){
                pcm[2*j]=pcm[2*j+1]=(int16_t)(4000*sinf(phase));
                phase+=6.2831853f*t.hz/16000.f;
            }
            if(esp_codec_dev_write(speaker,pcm,sizeof pcm)!=0) break;
        }
        memset(pcm,0,sizeof pcm);
        esp_codec_dev_write(speaker,pcm,sizeof pcm);
    }
}
void beeper_init(void){
    speaker=bsp_audio_codec_speaker_init();
    esp_codec_dev_sample_info_t info={.bits_per_sample=16,.channel=2,.sample_rate=16000};
    if(!speaker || esp_codec_dev_open(speaker,&info)!=0) return;
    tones=xQueueCreate(4,sizeof(tone_t));
    if(tones && xTaskCreate(audio_worker,"tones",4608,NULL,2,NULL)!=pdPASS){
        vQueueDelete(tones); tones=NULL;
    }
}
void beeper_set_enabled(bool on){enabled=on;}
void beeper_set_volume(uint8_t v){volume=v>100?100:v;}
void beeper_beep_while(uint32_t hz,uint32_t ms,bool (*active)(void)){
    tone_t t={hz,ms,active};
    if(tones && enabled) xQueueSend(tones,&t,0);
}
void beeper_beep(uint32_t hz,uint32_t ms){beeper_beep_while(hz,ms,NULL);}
void beeper_play_click(void){beeper_beep(1800,40);}
void beeper_play_startup(void){beeper_beep(1200,80);beeper_beep(1800,90);}
