#include "speed-ui.h"
#include "dashboard.h"
#include "../configui/config-save.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include <ctime>

extern const uint8_t dash_bin_start[] asm("_binary_dash_bin_start");
namespace {
lv_obj_t *screen,*canvas;
uint16_t *pixels;
void invalidate(int x1,int y1,int x2,int y2){
    lv_area_t area{x1,y1,x2,y2};
    lv_obj_invalidate_area(canvas,&area);
}
}
lv_obj_t *speed_ui_get_canvas(){
    if(screen) return canvas;
    screen=lv_obj_create(nullptr);
    lv_obj_remove_flag(screen,LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(screen,lv_color_black(),0);
    pixels=(uint16_t*)heap_caps_malloc(480*480*2,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    if(!pixels){
        auto label=lv_label_create(screen);
        lv_label_set_text(label,"Dashboard memory unavailable");
        lv_obj_center(label);
        return nullptr;
    }
    canvas=lv_canvas_create(screen);
    lv_canvas_set_buffer(canvas,pixels,480,480,LV_COLOR_FORMAT_RGB565);
    lv_obj_remove_flag(canvas,LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(canvas,LV_OBJ_FLAG_CLICKABLE);
    return canvas;
}
void speed_ui_draw_at(int page,float speed,int32_t x,int32_t y){
    static int previous=-1;
    static uint32_t last,started;
    static int origin=-1,target=-1;
    static float phase;
    static dashboard::Frame prior;
    speed_ui_get_canvas();
    bool entering=previous!=page || lv_screen_active()!=screen;
    if(lv_screen_active()!=screen) lv_screen_load(screen);
    if(!canvas) return;
    uint32_t now=esp_timer_get_time()/1000;
    if(!entering && now-last<25) return;
    uint32_t elapsed=now-last;
    last=now;
    const int index=page==6 ? config_save_get(CONFIG_SAVE_SPEED_RANGE) : page-6;
    auto frame=dashboard::compose(index,speed,obd::snapshot(),now,time(nullptr));
    entering=entering || index!=prior.index;
    // Interpolate only the pointer. The numbers show the newest sample.
    if(entering || frame.needle<0 || prior.needle<0){
        origin=target=frame.needle;
        started=now;
    }else if(frame.needle!=target){
        origin=prior.needle;
        target=frame.needle;
        started=now;
    }
    if(origin!=target && now-started<200){
        float t=float(now-started)/200;
        frame.needle=int(origin+(target-origin)*t+.5f);
    }
    if(index==4){
        if(entering) phase=0;
        else if(speed>0) phase=fmodf(phase+std::min<uint32_t>(elapsed,80)*std::min(1.3f,speed*.006f),256.f);
        frame.road=int(phase);
    }
    if(!entering && frame==prior) return;
    if(entering){
        lv_obj_set_pos(canvas,x,y);
        lv_obj_update_layout(canvas);
        lv_area_t bounds;
        lv_obj_get_coords(canvas,&bounds);
        ESP_LOGI("dashboard","bounds=%d,%d..%d,%d",int(bounds.x1),int(bounds.y1),int(bounds.x2),int(bounds.y2));
    }
    dashboard::render(pixels,dash_bin_start,frame,entering?nullptr:&prior,invalidate);
    if(entering) lv_obj_invalidate(canvas);
    prior=frame;
    previous=page;
    if(entering) ESP_LOGI("dashboard","page=%d free PSRAM=%u",page,(unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
}
