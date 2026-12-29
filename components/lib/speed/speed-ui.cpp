#include "speed-ui.h"
#include "dashboard.h"
#include "needle.h"
#include "../font/app-font.h"
#include "../configui/config-save.h"
#include "../gesture/gesture-lvgl.h"
#include "../i18n/i18n.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "nvs.h"
#include <ctime>

#ifdef ESP_PLATFORM
#include "../resources.h"
#else
// Desktop capture tool uses the original binary.
extern const uint8_t dash_bin_start[] asm("_binary_dash_bin_start");
static const uint8_t *resource_atlas(){return dash_bin_start+7*dashboard::bytes;}
static bool resource_background(unsigned index,uint16_t *out){
    if(index>=7 || !out) return false;
    memcpy(out,dash_bin_start+dashboard::bytes*index,dashboard::bytes);
    return true;
}
#endif
namespace {
lv_obj_t *screen,*canvas;
lv_obj_t *popup,*caption;
dashboard::Themes themes;
using dashboard::Choice;
void settings(bool save){
    nvs_handle_t h;
    esp_err_t rc=nvs_open("dash_theme",save?NVS_READWRITE:NVS_READONLY,&h);
    if(rc==ESP_OK){
        size_t bytes=sizeof themes.saved;
        if(save){
            rc=nvs_set_blob(h,"v1",themes.saved,bytes);
            if(rc==ESP_OK) rc=nvs_commit(h);
        }else{
            uint8_t values[3]{};
            if(nvs_get_blob(h,"v1",values,&bytes)==ESP_OK && bytes==sizeof values)
                for(int i=0;i<3;i++) themes.saved[i]=values[i]<3?values[i]:0;
        }
        nvs_close(h);
    }
    if(save && rc!=ESP_OK) ESP_LOGW("dashboard","theme save: %s",esp_err_to_name(rc));
}
void show_picker(){
    if(!popup){
        popup=lv_obj_create(screen);
        lv_obj_remove_style_all(popup);
        lv_obj_set_size(popup,306,92);
        lv_obj_center(popup);
        lv_obj_remove_flag(popup,LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_style_bg_opa(popup,LV_OPA_COVER,0);
        lv_obj_set_style_bg_color(popup,lv_color_hex(0x151d29),0);
        lv_obj_set_style_radius(popup,22,0);
        lv_obj_set_style_border_width(popup,2,0);
        lv_obj_set_style_border_color(popup,lv_color_hex(0x516075),0);
        for(int side:{-1,1}){
            auto arrow=lv_label_create(popup);
            lv_label_set_text(arrow,side<0?LV_SYMBOL_UP:LV_SYMBOL_DOWN);
            lv_obj_set_size(arrow,58,58);
            lv_obj_set_style_radius(arrow,16,0);
            lv_obj_set_style_bg_color(arrow,lv_color_hex(0x303e51),0);
            lv_obj_set_style_bg_opa(arrow,LV_OPA_COVER,0);
            lv_obj_set_style_text_font(arrow,&lv_font_montserrat_28,0);
            lv_obj_set_style_text_color(arrow,lv_color_white(),0);
            lv_obj_set_style_text_align(arrow,LV_TEXT_ALIGN_CENTER,0);
            lv_obj_set_style_pad_top(arrow,12,0);
            lv_obj_align(arrow,LV_ALIGN_CENTER,side*114,0);
        }
        caption=lv_image_create(popup);
        lv_obj_center(caption);
    }
    static lv_image_dsc_t titles[7]{};
    int id=themes.caption();
    auto &image=titles[id];
    image.header.magic=LV_IMAGE_HEADER_MAGIC;
    image.header.cf=LV_COLOR_FORMAT_RGB565;
    image.header.w=152;image.header.h=64;image.header.stride=304;
    image.data_size=dashboard::captionBytes;
    image.data=dashboard::atlas_captions(resource_atlas())+dashboard::captionBytes*id;
    lv_image_set_src(caption,&image);
    lv_obj_remove_flag(popup,LV_OBJ_FLAG_HIDDEN);
}
uint16_t *pixels,*lower_pixels,*base;
int cached_index=-1;
lv_obj_t *lower,*scroll_mark;
int offset,target;
lv_obj_t *vin_overlay,*vin_label,*vin_title,*vin_hint;
bool vin_open;
bool english(){return i18n_get_language()==I18N_LANGUAGE_EN;}

// The original Chinese titles are baked into both OBD backgrounds. Draw
// only the text strips in English, keeping the existing asset partition.
void localize_obd(lv_event_t *event){
    auto obj=static_cast<lv_obj_t*>(lv_event_get_target(event));
    const int index=obj==lower?6:cached_index;
    if((index!=5 && index!=6) || !english()) return;
    struct Tile { const char *title,*unit; };
    static constexpr Tile tiles[]={
        {"Clock","UTC+8"},{"Coolant",nullptr},{"Voltage",nullptr},
        {"Fuel rate",nullptr},{"Drive time","hh : mm : ss"},{"Trip A",nullptr},
        {"VIN",nullptr},{"Air/fuel ratio","Target AFR"},{"Trip B",nullptr},
        {"Acceleration",nullptr},{"Braking",nullptr},{"Boost",nullptr},
        {"Active PIDs","Valid readings"},{"Fault codes","Read only"},{"Speed alert",nullptr},
        {"Low voltage",nullptr},{"Coolant alert",nullptr},{"RPM alert",nullptr}
    };
    auto layer=lv_event_get_layer(event);
    lv_area_t bounds;
    lv_obj_get_coords(obj,&bounds);
    auto strip=[&](int x,int y,int w,int h,const char *text,const lv_font_t *font,
                   unsigned fg,unsigned bg){
        lv_area_t box{x-w/2,y-h/2,x+w/2-1,y+h/2-1};
        const auto &clip=layer->_clip_area;
        if(box.x2<clip.x1 || box.x1>clip.x2 || box.y2<clip.y1 || box.y1>clip.y2) return;
        lv_draw_rect_dsc_t rect;
        lv_draw_rect_dsc_init(&rect);
        rect.bg_color=lv_color_hex(bg);
        lv_draw_rect(layer,&rect,&box);
        lv_draw_label_dsc_t dsc;
        lv_draw_label_dsc_init(&dsc);
        dsc.text=text;
        dsc.font=font;
        dsc.color=lv_color_hex(fg);
        dsc.align=LV_TEXT_ALIGN_CENTER;
        box.y1=y-lv_font_get_line_height(font)/2;
        lv_draw_label(layer,&dsc,&box);
    };
    for(int i=0;i<9;i++){
        const auto &tile=tiles[(index-5)*9+i];
        int x=bounds.x1+80+i%3*160,y=bounds.y1+80+i/3*160;
        strip(x,y-10,140,24,tile.title,&lv_font_montserrat_18,0xd3dee8,0x10161e);
        if(tile.unit) strip(x,y+54,134,22,tile.unit,&lv_font_montserrat_14,0x97abbf,0x10161e);
        if(index==5 && i==6) strip(x-7,y+34,86,28,"View",&lv_font_montserrat_18,0x00ffff,0x263849);
    }
}
void hide_vin(){
    if(vin_overlay) lv_obj_add_flag(vin_overlay,LV_OBJ_FLAG_HIDDEN);
    vin_open=false;
}
void update_vin(bool request){
    auto vin=obd::vehicle_vin(request);
    const char *value=vin.status==obd::Vin::ready ? vin.text :
                      vin.status==obd::Vin::offline ? i18n_get(I18N_RAD_READY) :
                      vin.status==obd::Vin::failed ? (english()?"No data":"暂无数据") :
                      (english()?"Reading...":"读取中...");
    if(strcmp(lv_label_get_text(vin_label),value)){
        lv_obj_set_style_text_font(vin_label,vin.status==obd::Vin::ready ?
                                   &lv_font_montserrat_28 : &app_font_22,0);
        lv_label_set_text(vin_label,value);
    }
}
void show_vin(){
    if(!vin_overlay){
        vin_overlay=lv_obj_create(screen);
        lv_obj_remove_style_all(vin_overlay);
        lv_obj_set_size(vin_overlay,480,480);
        lv_obj_remove_flag(vin_overlay,LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_style_bg_color(vin_overlay,lv_color_black(),0);
        lv_obj_set_style_bg_opa(vin_overlay,LV_OPA_70,0);
        auto card=lv_obj_create(vin_overlay);
        lv_obj_remove_style_all(card);
        lv_obj_set_size(card,424,180);
        lv_obj_center(card);
        lv_obj_remove_flag(card,LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_style_radius(card,22,0);
        lv_obj_set_style_bg_color(card,lv_color_hex(0x151d29),0);
        lv_obj_set_style_bg_opa(card,LV_OPA_COVER,0);
        lv_obj_set_style_border_width(card,2,0);
        lv_obj_set_style_border_color(card,lv_color_hex(0x42627a),0);
        auto label=[card](const char *text,int y,unsigned color){
            auto obj=lv_label_create(card);
            lv_obj_set_style_text_font(obj,&app_font_22,0);
            lv_obj_set_style_text_color(obj,lv_color_hex(color),0);
            lv_label_set_text(obj,text);
            lv_obj_align(obj,LV_ALIGN_CENTER,0,y);
            return obj;
        };
        vin_title=label("",-53,0xd3dee8);
        vin_label=label("",0,0x00ffff);
        vin_hint=label("",54,0x97abbf);
    }
    lv_label_set_text(vin_title,english()?"Vehicle VIN":"车辆 VIN 码");
    lv_label_set_text(vin_hint,english()?"Tap to close":"点按关闭");
    update_vin(true);
    lv_obj_move_foreground(vin_overlay);
    lv_obj_remove_flag(vin_overlay,LV_OBJ_FLAG_HIDDEN);
    vin_open=true;
}
void layout_obd(int pos){
    lv_obj_set_y(canvas,-pos);
    lv_obj_set_y(lower,480-pos);
    lv_obj_set_y(scroll_mark,22+pos*218/480);
}
void close_obd(){
    hide_vin();
    if(!lower) return;
    lv_obj_delete(lower);
    lv_obj_delete(scroll_mark);
    heap_caps_free(lower_pixels);
    lower=nullptr;
    lower_pixels=nullptr;
}
void open_obd(){
    offset=target=0;
    if(lower){layout_obd(0); return;}
    lower_pixels=(uint16_t*)heap_caps_malloc(480*480*2,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    if(!lower_pixels){
        ESP_LOGW("dashboard","OBD using shared canvas");
        return;
    }
    lower=lv_canvas_create(screen);
    lv_obj_add_event_cb(lower,localize_obd,LV_EVENT_DRAW_MAIN_END,nullptr);
    lv_canvas_set_buffer(lower,lower_pixels,480,480,LV_COLOR_FORMAT_RGB565);
    lv_obj_remove_flag(lower,lv_obj_flag_t(LV_OBJ_FLAG_SCROLLABLE|LV_OBJ_FLAG_CLICKABLE));
    scroll_mark=lv_obj_create(screen);
    lv_obj_remove_style_all(scroll_mark);
    lv_obj_set_size(scroll_mark,4,218);
    lv_obj_set_x(scroll_mark,473);
    lv_obj_set_style_bg_color(scroll_mark,lv_color_hex(0xffb629),0);
    lv_obj_set_style_bg_opa(scroll_mark,LV_OPA_COVER,0);
    layout_obd(0);
}
void invalidate_obd(int x1,int y1,int x2,int y2){
    int y=480-offset;
    lv_area_t area{x1,y1+y,x2,y2+y};
    lv_obj_invalidate_area(lower,&area);
}
void invalidate(int x1,int y1,int x2,int y2){
    lv_area_t area{x1,y1-offset,x2,y2-offset};
    lv_obj_invalidate_area(canvas,&area);
}
}
bool speed_theme_action(int page,Choice op){
    if(page==2){
        auto preview=ges_layout_preview();
        if(op==Choice::open) ges_layout_set_preview(ges_layout_type());
        else if(!preview || op==Choice::none) return false;
        else if(op==Choice::up || op==Choice::down) ges_layout_set_preview(preview==2?3:2);
        else if(op==Choice::cancel) ges_layout_set_preview(0);
        else if(op==Choice::accept){
            if(config_save_set(CONFIG_SAVE_ATTITUDE_TYPE,preview)) ges_layout_set_preview(0);
            else ESP_LOGW("dashboard","attitude layout save failed");
        }
        return true;
    }
    if(page==11 && vin_open){
        if(op==Choice::cancel || op==Choice::accept) hide_vin();
        return true;
    }
    if(op==Choice::none || !canvas || lv_screen_active()!=screen || dashboard::Themes::slot(page)<0) return false;
    if(op!=Choice::open && themes.current<0) return false;
    if(op==Choice::consume) return true;
    bool changed=op==Choice::accept && themes.saved[themes.current]!=themes.preview;
    themes.apply(page,op);
    if(changed) settings(true);
    if(themes.current<0) lv_obj_add_flag(popup,LV_OBJ_FLAG_HIDDEN);
    else show_picker();
    ESP_LOGI("dashboard","theme page=%d selection=%d picker=%d",page,themes.value(page)+1,themes.current>=0);
    return true;
}
bool speed_theme_touch(int page,int x,int y,int dx,int dy){
    if(page==2 && ges_layout_preview())
        return speed_theme_action(page,dashboard::Themes::picker_touch(x,y,dx,dy));
    if(page==11 && canvas && lv_screen_active()==screen){
        if(vin_open){
            if(abs(dx)<=20 && abs(dy)<=20) hide_vin();
            return true;
        }
        if((!lower || offset==target) && dashboard::vin_tap(x,y,dx,dy,lower?offset:target)){
            show_vin();
            return true;
        }
    }
    if(page==11 && abs(dy)>abs(dx) && abs(dy)>=40){
        if((dy>0 && y<=54) || (dy<0 && y>=440)) return false;
        int rows=std::clamp((abs(dy)+70)/140,1,3);
        target=lower?std::clamp(target+(dy<0?rows:-rows)*160,0,480):(dy<0?480:0);
        return true;
    }
    return speed_theme_action(page,themes.touch(page,x,y,dx,dy));
}
void speed_ui_release_canvas(){
    if(!screen || lv_screen_active()==screen) return;
    close_obd();
    if(canvas) lv_obj_delete(canvas);
    canvas=nullptr;
    heap_caps_free(pixels);
    heap_caps_free(base);
    pixels=base=nullptr;
    cached_index=-1;
}
lv_obj_t *speed_ui_get_canvas(){
    if(canvas) return canvas;
    static lv_obj_t *error_label;
    static int64_t retry_at;
    if(!screen){
        settings(false);
        screen=lv_obj_create(nullptr);
        lv_obj_add_event_cb(screen,[](lv_event_t*){close_obd();},LV_EVENT_SCREEN_UNLOADED,nullptr);
        lv_obj_remove_flag(screen,LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_style_bg_color(screen,lv_color_black(),0);
    }
    const int64_t now=esp_timer_get_time();
    if(now<retry_at) return nullptr;
    constexpr size_t bytes=480*480*sizeof(*pixels);
    constexpr auto caps=MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT;
    if(!resource_atlas()){
        if(!error_label){
            error_label=lv_label_create(screen);
            lv_label_set_text(error_label,"Dashboard assets unavailable");
            lv_obj_center(error_label);
        }
        return nullptr;
    }
    if(!base) base=static_cast<uint16_t*>(heap_caps_malloc(bytes,caps));
    if(base) pixels=static_cast<uint16_t*>(heap_caps_malloc(bytes,caps));
    if(!pixels){
        retry_at=now+1000000;
        if(!error_label){
            ESP_LOGE("dashboard","canvas needs %u bytes, free=%u largest=%u",
                     (unsigned)bytes,(unsigned)heap_caps_get_free_size(caps),
                     (unsigned)heap_caps_get_largest_free_block(caps));
            error_label=lv_label_create(screen);
            lv_label_set_text(error_label,"Dashboard memory unavailable\nRetrying...");
            lv_obj_center(error_label);
        }
        return nullptr;
    }
    if(error_label){
        lv_obj_delete(error_label);
        error_label=nullptr;
    }
    ESP_LOGI("dashboard","reserved %u bytes in PSRAM",(unsigned)bytes);
    canvas=lv_canvas_create(screen);
    lv_obj_move_to_index(canvas,0); // Keep retained theme and VIN overlays above it.
    lv_obj_add_event_cb(canvas,localize_obd,LV_EVENT_DRAW_MAIN_END,nullptr);
    lv_canvas_set_buffer(canvas,pixels,480,480,LV_COLOR_FORMAT_RGB565);
    lv_obj_remove_flag(canvas,LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(canvas,LV_OBJ_FLAG_CLICKABLE);
    return canvas;
}
void speed_ui_draw_at(int page,float speed,int32_t x,int32_t y){
    static int previous=-1;
    static uint32_t last;
    static dashboard::Needle needle;
    static float phase;
    static dashboard::Frame prior;
    speed_ui_get_canvas();
    bool entering=previous!=page || lv_screen_active()!=screen;
    if(lv_screen_active()!=screen) lv_screen_load(screen);
    if(!canvas) return;
    const int64_t now_us=esp_timer_get_time();
    uint32_t now=now_us/1000;
    // Schedule against a fixed clock so loop jitter doesn't accumulate.
    static int64_t next;
    const int period=(page==6 || page==9)?16667:25000;
    if(!entering && now_us<next) return;
    // Skip missed slots after a long frame, keeping the original phase.
    if(entering || now_us-next>=2*period) next=now_us;
    next+=period;
    if(next<=now_us) next+=period;
    uint32_t elapsed=now-last;
    last=now;
    if(entering){
        if(page==11) open_obd();
        else { close_obd(); offset=target=0; }
    }
    const int index=page==6 ? config_save_get(CONFIG_SAVE_SPEED_RANGE) :
                    page==11 && !lower && target ? 6 : page-6;
    if(cached_index!=index){
        if(!resource_background(index,base)) return;
        cached_index=index;
    }
    const auto sample=obd::snapshot();
    const bool gpsSpeed=page==6 && config_save_get(CONFIG_SAVE_SPEED_SOURCE)==SPEED_GPS;
    auto frame=dashboard::compose(index,speed,sample,now,time(nullptr),
        config_save_get(CONFIG_SAVE_SPEED_LIMIT),100*config_save_get(CONFIG_SAVE_RPM_HUNDREDS),gpsSpeed);
    if(entering && themes.current>=0){
        themes.apply(page,Choice::cancel);
        lv_obj_add_flag(popup,LV_OBJ_FLAG_HIDDEN);
    }
    frame.theme=themes.value(page);
    entering=entering || index!=prior.index || frame.theme!=prior.theme || frame.gpsOnly!=prior.gpsOnly;
    // Interpolate only the pointer. The numbers show the newest sample.
    if(index<=3){
        const auto metric=index==3?obd::Rpm:obd::Speed;
        uint32_t stamp=std::isfinite(sample.get(metric,now))?sample.stamp[metric]:0;
        if(gpsSpeed) stamp=0;
        frame.needle=needle.update(frame.needle,stamp,now,entering);
    }
    if(index==4){
        if(entering) phase=0;
        else if(speed>0) phase=fmodf(phase+std::min<uint32_t>(elapsed,80)*std::min(1.3f,speed*.006f),256.f);
        frame.road=int(phase);
    }
    if(page==11 && lower){
        static dashboard::Frame old_lower;
        if(offset!=target){
            int step=std::clamp(int(elapsed)*2,16,112);
            offset+=std::clamp(target-offset,-step,step);
            layout_obd(offset);
        }
        auto details=dashboard::compose(6,speed,sample,now,time(nullptr),
            config_save_get(CONFIG_SAVE_SPEED_LIMIT),100*config_save_get(CONFIG_SAVE_RPM_HUNDREDS));
        if(entering || !(details==old_lower)){
            // Decode straight into the detail canvas. No second 450 KiB backing image.
            if(!resource_background(6,lower_pixels)) return;
            dashboard::render_layers(lower_pixels,lower_pixels,resource_atlas(),details,nullptr,invalidate_obd);
            old_lower=details;
        }
    }
    if(vin_open) update_vin(false);
    if(!entering && frame==prior) return;
    if(entering){
        lv_obj_set_pos(canvas,x,y);
        lv_obj_update_layout(canvas);
        lv_area_t bounds;
        lv_obj_get_coords(canvas,&bounds);
        ESP_LOGI("dashboard","bounds=%d,%d..%d,%d",int(bounds.x1),int(bounds.y1),int(bounds.x2),int(bounds.y2));
    }
    dashboard::render_layers(pixels,base,resource_atlas(),frame,entering?nullptr:&prior,invalidate);
    if(entering) lv_obj_invalidate(canvas);
    prior=frame;
    previous=page;
    if(entering) ESP_LOGI("dashboard","page=%d free PSRAM=%u",page,(unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
}
