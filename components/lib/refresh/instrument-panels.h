#pragma once
#include "../BATTERY/battery.h"
#include "../font/app-font.h"
#include "../gps/gpsdata.h"
#include "../gesture/gesdata.h"
#include "../speed/obd.h"
#include "../configui/config-save.h"
#include <ctime>

namespace panels {
static lv_obj_t *box(lv_obj_t *parent,int x,int y,int w,int h,unsigned rgb,int radius=0){
    auto o=lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_remove_flag(o,lv_obj_flag_t(LV_OBJ_FLAG_SCROLLABLE|LV_OBJ_FLAG_CLICKABLE));
    lv_obj_set_size(o,w,h);
    lv_obj_set_pos(o,x,y);
    lv_obj_set_style_bg_color(o,lv_color_hex(rgb),0);
    lv_obj_set_style_bg_opa(o,LV_OPA_COVER,0);
    lv_obj_set_style_radius(o,radius,0);
    return o;
}
static lv_obj_t *label(lv_obj_t *parent,int x,int y,const char *text,unsigned rgb,bool big=false){
    auto o=lv_label_create(parent);
    lv_obj_set_style_text_font(o,big?&lv_font_montserrat_28:&app_font_22,0);
    lv_obj_set_style_text_color(o,lv_color_hex(rgb),0);
    lv_label_set_text(o,text);
    lv_obj_align(o,LV_ALIGN_CENTER,x-240,y-240);
    return o;
}
static void update(lv_obj_t *o,const char *s){
    if(strcmp(lv_label_get_text(o),s)) lv_label_set_text(o,s);
}
static void draw_g(const ges_data_t &data,uint32_t now){
    static lv_obj_t *root,*ball,*fields[4],*state;
    static float peak;
    static uint32_t last;
    constexpr int radius=196, ball_radius=16;
    constexpr int origin=240-ball_radius, tick_radius=radius-11;
    constexpr unsigned yellow=0xffff00;
    if(!root){
        root=box(nullptr,0,0,480,480,0x080e16);
        for(int r:{radius,radius/2,12}){
            auto ring=box(root,240-r,240-r,2*r,2*r,0,LV_RADIUS_CIRCLE);
            lv_obj_set_style_bg_opa(ring,LV_OPA_TRANSP,0);
            lv_obj_set_style_border_color(ring,lv_color_hex(yellow),0);
            lv_obj_set_style_border_width(ring,r==radius?3:2,0);
        }
        box(root,240-radius,239,2*radius,2,0x878722);
        box(root,239,240-radius,2,2*radius,0x878722);
        for(int i=0;i<36;i++){
            float a=i*.174532925f;
            int d=i%3?3:6;
            box(root,240+lroundf(tick_radius*cosf(a))-d/2,240+lroundf(tick_radius*sinf(a))-d/2,d,d,yellow,d);
        }
        label(root,263,217,"0",yellow);
        label(root,285,181,"0.5",yellow);
        label(root,333,115,"1.0",yellow);
        label(root,240,15,"BRAKE",yellow);
        label(root,240,464,"ACCEL",yellow);
        label(root,18,240,"L",yellow);
        label(root,462,240,"R",yellow);
        const char *names[]={"LAT G","LONG G","TOTAL G","PEAK G"};
        for(int i=0;i<4;i++){
            // Keep the upper pair below the battery overlay (y=9..30).
            int x=i%2?426:54,y=i<2?46:431;
            label(root,x,y,names[i],0x9caec2);
            fields[i]=label(root,x,y+27,"--",0xf6f9ff);
            lv_obj_set_style_text_font(fields[i],&lv_font_montserrat_22,0);
        }
        state=label(root,240,289,"",0xffffff);
        ball=box(root,origin,origin,2*ball_radius,2*ball_radius,0xff2036,ball_radius);
        lv_obj_set_style_border_width(ball,2,0);
        lv_obj_set_style_border_color(ball,lv_color_hex(0xff9e93),0);
    }
    if(lv_screen_active()!=root){
        peak=0;
        lv_screen_load(root);
    }else if(now-last<32) return;
    last=now;
    float x=data.g_right,y=data.g_forward;
    if(fabsf(x)<.012f) x=0;
    if(fabsf(y)<.012f) y=0;
    float total=hypotf(x,y);
    if(data.g_valid){
        peak=fmaxf(peak,total);
        float k=radius/fmaxf(1,total);
        lv_obj_set_pos(ball,origin+lroundf(x*k),origin-lroundf(y*k));
        lv_obj_remove_flag(ball,LV_OBJ_FLAG_HIDDEN);
        update(state,"");
    }else{
        lv_obj_add_flag(ball,LV_OBJ_FLAG_HIDDEN);
        update(state,data.attitude_status==1?"HOLD STILL":"NO DATA");
    }
    float values[]={x,y,total,peak};
    for(int i=0;i<4;i++){
        char s[18]="--";
        if(data.g_valid) snprintf(s,sizeof s,i<2?"%+.2f":"%.2f",values[i]);
        update(fields[i],s);
    }
}

static lv_obj_t *drawer,*rows[5];
static bool opened;
static uint32_t refreshed;
static void move(void *obj,int32_t y){lv_obj_set_y((lv_obj_t*)obj,y);}
static void toggle(bool show){
    if(!drawer){
        drawer=box(lv_layer_top(),0,-480,480,480,0x0b1420);
        const char *names[]={"BATTERY","GPS","OBD","QMI8658","SPEED"};
        for(int i=0;i<5;i++){
            int y=117+i*64;
            box(drawer,36,y-28,408,56,0x172638,14);
            label(drawer,117,y,names[i],0xa7bcd4);
            rows[i]=label(drawer,319,y,"--",0xf7fafc);
        }
        box(drawer,192,448,96,5,0xffff00,3);
    }
    lv_obj_update_layout(drawer);
    opened=show;
    refreshed=0;
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a,drawer);
    lv_anim_set_exec_cb(&a,move);
    lv_anim_set_values(&a,lv_obj_get_y(drawer),show?0:-480);
    lv_anim_set_duration(&a,180);
    lv_anim_set_path_cb(&a,lv_anim_path_ease_out);
    lv_anim_start(&a);
}
static bool active(){
    return opened || (drawer && lv_anim_get(drawer,move));
}
static void status(const ges_data_t &imu,const gps_data_t &gps,uint32_t now){
    if(!opened || (refreshed && now-refreshed<500)) return;
    refreshed=now;
    static auto clock_label=label(drawer,240,50,"--:--:--",0xffff00,true);
    char s[40]="--:--:--";
    time_t t=time(nullptr);
    if(t>1700000000){
        t+=8*3600;
        snprintf(s,sizeof s,"%02d:%02d:%02d",int(t/3600%24),int(t/60%60),int(t%60));
    }
    update(clock_label,s);
    auto battery=battery_get_status();
    snprintf(s,sizeof s,"%d%%%s",battery.percent,battery.charging?"  CHG":"");
    update(rows[0],battery.state==BATTERY_STATE_PRESENT_ESTIMATED?s:"--");
    snprintf(s,sizeof s,"%s  %d SAT",gps.fix_valid?"FIX":"NO FIX",gps.gps_sat_num+gps.beidou_sat_num);
    update(rows[1],s);
    auto obd_data=obd::snapshot();
    float v=obd_data.get(obd::Volts,now);
    snprintf(s,sizeof s,"ONLINE  %.1f V",v);
    update(rows[2],!obd_data.online?"OFFLINE":std::isfinite(v)?s:"ONLINE");
    update(rows[3],imu.attitude_status==0?"READY":imu.attitude_status==1?"HOLD STILL":"NO DATA");
    update(rows[4],config_save_get(CONFIG_SAVE_SPEED_SOURCE)==SPEED_GPS?"GPS":"OBD");
}
}
