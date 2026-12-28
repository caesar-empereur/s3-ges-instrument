#include "gps-ui-lvgl.h"
#include "gps-ui-config.h"
#include "coordinate-display.h"
#include "../configui/config-save.h"
#include "../font/app-font.h"
#include "../i18n/i18n.h"
#include "gps-link-diag.h"
#include "elevation-history.h"
#include <algorithm>
#include <cstring>

extern "C" {
LV_FONT_DECLARE(inclinometer_digits_72);
LV_FONT_DECLARE(gps_digits_104);
LV_FONT_DECLARE(gps_digits_124);
LV_FONT_DECLARE(gps_digits_88);
LV_FONT_DECLARE(elevation_digits);
}

static lv_obj_t *gps_screen_lv,*gps_canvas_lv;
static lv_obj_t *title[4], *value[4], *detail[4], *satellites[2];
static lv_obj_t *courseLabel,*course;
static int32_t gps_canvas_x,gps_canvas_y;

static lv_obj_t *label(int x,int y,const lv_font_t *font,uint32_t color=GPS_COLOR_LV,lv_obj_t *parent=nullptr)
{
    auto obj=lv_label_create(parent?parent:gps_canvas_lv);
    lv_label_set_text(obj,"");
    lv_obj_set_style_text_color(obj,lv_color_hex(color),0);
    lv_obj_set_style_text_font(obj,font,0);
    lv_obj_align(obj,LV_ALIGN_CENTER,GPS_UI_X(x)-GPS_SP_W_LV/2,GPS_UI_Y(y)-GPS_SP_H_LV/2);
    return obj;
}

static void set_text(lv_obj_t *obj,const char *text)
{
    if(strcmp(lv_label_get_text(obj),text)) lv_label_set_text(obj,text);
}

static void set_measurement(lv_obj_t *obj, int number, bool valid,lv_obj_t *metres=nullptr)
{
    char text[12];
    if(valid) snprintf(text,sizeof text,"%d",number);
    else strcpy(text,"--");
    if(!strcmp(lv_label_get_text(obj),text)) return;

    // Use native glyphs so partial redraws need no transformed layer.
    const lv_font_t *fonts[]={&elevation_digits,&gps_digits_124,&gps_digits_104,&gps_digits_88,&inclinometer_digits_72,&lv_font_montserrat_48};
    for(auto font:fonts){
        if(!metres && font==&elevation_digits) continue;
        lv_point_t size;
        lv_text_get_size(&size,text,font,0,0,LV_COORD_MAX,LV_TEXT_FLAG_NONE);
        if(size.x<=GPS_UI_X(metres?320:220) || font==&lv_font_montserrat_48){
            if(lv_obj_get_style_text_font(obj,LV_PART_MAIN)!=font) lv_obj_set_style_text_font(obj,font,0);
            if(metres) lv_obj_align(metres,LV_ALIGN_CENTER,GPS_UI_X(56)+size.x/2,
                                    GPS_UI_Y(124)-GPS_SP_H_LV/2+(valid?size.y/2-17:13));
            break;
        }
    }
    lv_label_set_text(obj,text);
}

static void gps_ui_lvgl_create()
{
    gps_screen_lv=lv_obj_create(nullptr);
    lv_obj_remove_flag(gps_screen_lv,LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(gps_screen_lv,lv_color_hex(GPS_BG_COLOR_LV),0);
    lv_obj_set_style_pad_all(gps_screen_lv,0,0);
    lv_obj_set_style_border_width(gps_screen_lv,0,0);
    gps_canvas_lv=lv_obj_create(gps_screen_lv);
    lv_obj_remove_style_all(gps_canvas_lv);
    lv_obj_remove_flag(gps_canvas_lv,LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(gps_canvas_lv,GPS_SP_W_LV,GPS_SP_H_LV);
    lv_obj_set_style_bg_color(gps_canvas_lv,lv_color_hex(GPS_BG_COLOR_LV),0);
    lv_obj_set_style_bg_opa(gps_canvas_lv,LV_OPA_COVER,0);
    for(int i=0;i<3;i++){
        auto line=lv_obj_create(gps_canvas_lv);
        lv_obj_remove_style_all(line);
        lv_obj_set_size(line,i==1?2:GPS_UI_X(i==2?196:440),i==1?GPS_UI_Y(392):2);
        lv_obj_align(line,LV_ALIGN_CENTER,i==2?-GPS_UI_X(120):0,i==2?-GPS_UI_Y(99):0);
        lv_obj_set_style_bg_color(line,lv_color_hex(0x124149),0);
        lv_obj_set_style_bg_opa(line,LV_OPA_COVER,0);
    }
    // Longitude, latitude, speed, altitude.
    static constexpr uint32_t colors[]={0xFF72B6,0xB78AFF,GPS_COLOR_LV,0x45F584};
    for(int i=0;i<4;i++){
        int x=i==3?360:120;
        title[i]=label(i<2?x:x-33,i<2?69+94*i:285,i<2?&app_font_22:&app_font_28,colors[i]);
        value[i]=label(x,i<2?109+94*i:385,i<2?&lv_font_montserrat_22:&gps_digits_124,colors[i]);
        if(i>=2) detail[i]=label(x+57,286,&lv_font_montserrat_22,colors[i]);
    }
    courseLabel=label(360,85,&app_font_28,0xFFCD68);
    course=label(360,162,&lv_font_montserrat_48,0xFFCD68);
    satellites[0]=label(84,24,&lv_font_montserrat_18);
    satellites[1]=label(321,24,&lv_font_montserrat_18);
}

static void gps_ui_update(const gps_data_t &gps,int32_t x,int32_t y)
{
    if(!gps_screen_lv) gps_ui_lvgl_create();
    if(gps_canvas_x!=x || gps_canvas_y!=y){
        gps_canvas_x=x; gps_canvas_y=y;
        lv_obj_set_pos(gps_canvas_lv,x,y);
    }
    const i18n_text_id_t ids[]={I18N_GPS_LON,I18N_GPS_LAT,I18N_GPS_VEL,I18N_GPS_ALT};
    for(int i=0;i<4;i++) set_text(title[i],i18n_get(ids[i]));
    char buf[48];
    for(int i=0;i<2;i++){
        CoordinateDisplay d(i?gps.latitude:gps.longitude,i!=0,gps.fix_valid);
        snprintf(buf,sizeof buf,"%s %s",d.degrees,d.minutes);
        set_text(value[i],buf);
    }
    set_text(courseLabel,i18n_get(I18N_HEADING_GPS));
    if(gps.fix_valid && gps.heading_valid) snprintf(buf,sizeof buf,"%d°",gps.heading%360);
    else strcpy(buf,"--°");
    set_text(course,buf);
    bool knots=config_save_get(CONFIG_SAVE_SPEED_UNIT)==KNOT;
    bool feet=config_save_get(CONFIG_SAVE_ALTITUDE_UNIT)==FEET;
    int speed=knots?gps.speed_kont:gps.speed;
    set_measurement(value[2],speed,gps.speed_valid);
    set_text(detail[2],knots?"KT":"KM/H");
    set_measurement(value[3],feet?gps.altitude_feet:gps.altitude,gps.altitude_valid);
    set_text(detail[3],feet?"ft":"m");
    gps_link_status_t link{};
    gps_link_get_status(&link);
    snprintf(buf,sizeof buf,"GPS %d",gps.gps_sat_num);
    set_text(satellites[0],link.locked?buf:"GPS --");
    snprintf(buf,sizeof buf,"BD %d",gps.beidou_sat_num);
    set_text(satellites[1],link.locked?buf:"BD --");
}

void gps_ui_draw_at(gps_data_t gps_data, int32_t x, int32_t y)
{
    gps_ui_update(gps_data, x, y);

    if(lv_obj_get_parent(gps_canvas_lv) != gps_screen_lv) {
        lv_obj_set_parent(gps_canvas_lv, gps_screen_lv);
        lv_obj_set_pos(gps_canvas_lv, x, y);
    }

    if(lv_screen_active() != gps_screen_lv) {
        lv_screen_load(gps_screen_lv);
    }
}

void gps_ui_draw_embedded_at(gps_data_t gps_data, lv_obj_t * parent, int32_t x, int32_t y)
{
    if(parent == NULL) {
        return;
    }

    gps_ui_update(gps_data, x, y);
    if(lv_obj_get_parent(gps_canvas_lv) != parent) {
        lv_obj_set_parent(gps_canvas_lv, parent);
    }
    lv_obj_set_pos(gps_canvas_lv, x, y);
    lv_obj_clear_flag(gps_canvas_lv, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(gps_canvas_lv);
}

lv_obj_t * gps_ui_lvgl_get_screen(void)
{
    if(gps_screen_lv == NULL) {
        gps_ui_lvgl_create();
    }
    return gps_screen_lv;
}

lv_obj_t * gps_ui_lvgl_get_canvas(void)
{
    if(gps_canvas_lv == NULL) {
        gps_ui_lvgl_create();
    }
    return gps_canvas_lv;
}

namespace {
using elevation::History;
History history;
lv_obj_t *altScreen,*altPanel,*altTitle,*altValue,*altUnit,*trendTitle,*chart,*ticks[3],*levels[3];
constexpr uint32_t aqua=0x55E7D6;
constexpr int left=88,top=292,bottom=416;
int low,high;

void drawElevation(lv_event_t *event){
    auto layer=lv_event_get_layer(event);
    lv_area_t origin;
    lv_obj_get_coords(chart,&origin);
    lv_draw_line_dsc_t pen;
    lv_draw_line_dsc_init(&pen);
    pen.round_start=pen.round_end=1;
    auto line=[&](int x,int y,int x2,int y2,int width,uint32_t color){
        pen.color=lv_color_hex(color);
        pen.width=width;
        pen.p1.x=origin.x1+GPS_UI_X(x); pen.p1.y=origin.y1+GPS_UI_Y(y);
        pen.p2.x=origin.x1+GPS_UI_X(x2); pen.p2.y=origin.y1+GPS_UI_Y(y2);
        lv_draw_line(layer,&pen);
    };
    line(24,226,456,226,1,0x314450);
    line(25,161,48,130,4,aqua);
    line(48,130,63,148,4,aqua);
    line(63,148,72,138,4,aqua);
    line(72,138,89,161,4,aqua);
    line(89,161,25,161,4,aqua);
    for(int i=0;i<3;i++){
        line(left,top+62*i,448,top+62*i,1,0x29414D);
        line(left+180*i,top,left+180*i,bottom,1,0x29414D);
    }
    if(high<=low) return;
    int prev=-1;
    lv_draw_rect_dsc_t shade;
    lv_draw_rect_dsc_init(&shade);
    shade.bg_grad.dir=LV_GRAD_DIR_VER;
    shade.bg_grad.stops_count=2;
    shade.bg_grad.stops[0].color=lv_color_hex(0x289C9A);
    shade.bg_grad.stops[1].color=lv_color_hex(0x122C3A);
    shade.bg_grad.stops[0].opa=shade.bg_grad.stops[1].opa=LV_OPA_COVER;
    shade.bg_grad.stops[0].frac=0;
    shade.bg_grad.stops[1].frac=255;
    for(unsigned i=0;i<history.size;i++){
        int h=history.samples[i];
        if(h==History::missing){prev=-1;continue;}
        int x=left+3*i,y=bottom-(h-low)*(bottom-top)/(high-low);
        if(prev>=0){
            lv_area_t r{origin.x1+GPS_UI_X(x-3),origin.y1+GPS_UI_Y((prev+y)/2),
                        origin.x1+GPS_UI_X(x)-1,origin.y1+GPS_UI_Y(bottom)};
            lv_draw_rect(layer,&shade,&r);
            line(x-3,prev,x,y,3,aqua);
        }
        if(i+1==history.size || history.samples[i+1]==History::missing)
            line(x-1,y,x+1,y,6,aqua);
        prev=y;
    }
}

void createElevation(){
    altScreen=lv_obj_create(nullptr);
    lv_obj_remove_style_all(altScreen);
    lv_obj_remove_flag(altScreen,LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(altScreen,lv_color_hex(0x0D1521),0);
    lv_obj_set_style_bg_opa(altScreen,LV_OPA_COVER,0);
    altPanel=lv_obj_create(altScreen);
    lv_obj_remove_style_all(altPanel);
    lv_obj_remove_flag(altPanel,LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(altPanel,LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(altPanel,GPS_SP_W_LV,GPS_SP_H_LV);
    chart=lv_obj_create(altPanel);
    lv_obj_remove_style_all(chart);
    lv_obj_remove_flag(chart,LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(chart,LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(chart,GPS_SP_W_LV,GPS_SP_H_LV);
    lv_obj_add_event_cb(chart,drawElevation,LV_EVENT_DRAW_MAIN,nullptr);
    altTitle=label(57,94,&app_font_28,0xFFFFFF,altPanel);
    altValue=label(268,124,&elevation_digits,0xFFFFFF,altPanel);
    altUnit=label(436,175,&lv_font_montserrat_40,aqua,altPanel);
    lv_label_set_text(altUnit,"m");
    trendTitle=label(127,256,&app_font_28,0xFFFFFF,altPanel);
    for(int i=0;i<3;i++){
        ticks[i]=label(88+172*i,444,&lv_font_montserrat_18,0xC7D8E1,altPanel);
        levels[i]=label(43,top+62*i,&lv_font_montserrat_18,0xC7D8E1,altPanel);
    }
}
}

void elevation_sample(const gps_data_t *gps,uint32_t now_ms){
    history.update(*gps,now_ms);
}

void elevation_draw_at(const gps_data_t *gps,int32_t x,int32_t y){
    static uint32_t rendered=UINT32_MAX;
    if(!altScreen) createElevation();
    lv_obj_set_pos(altPanel,x,y);
    set_text(altTitle,i18n_get(I18N_PAGE_ELEVATION));
    const auto titleFont=i18n_get_language()==I18N_LANGUAGE_EN?&app_font_22:&app_font_28;
    if(lv_obj_get_style_text_font(altTitle,LV_PART_MAIN)!=titleFont)
        lv_obj_set_style_text_font(altTitle,titleFont,0);
    set_text(trendTitle,i18n_get(I18N_ELEVATION_TREND));
    set_measurement(altValue,gps->altitude,gps->fix_valid && gps->altitude_valid,altUnit);
    if(rendered!=history.revision){
        rendered=history.revision;
        low=INT16_MAX;high=INT16_MIN;
        for(unsigned i=0;i<history.size;i++){
            int h=history.samples[i];
            if(h==History::missing) continue;
            low=std::min(low,h);high=std::max(high,h);
        }
        if(high>=low){
            int step=high-low>=150?50:high-low>=50?10:5;
            int mid=int(std::round((high+low)/(2.0*step)))*step;
            int half=std::max(10,(std::max(high-mid,mid-low)/step+1)*step);
            low=mid-half;high=mid+half;
        }
        for(int i=0;i<3;i++){
            char time[6]="--:--",height[16]="--";
            if(history.size) history.tickLabel(i,time);
            if(high>low) snprintf(height,sizeof height,"%d",high-i*(high-low)/2);
            set_text(ticks[i],time);
            set_text(levels[i],height);
        }
        lv_obj_invalidate(chart);
    }
    if(lv_screen_active()!=altScreen) lv_screen_load(altScreen);
}
