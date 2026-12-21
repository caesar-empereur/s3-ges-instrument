#include "gps-ui-lvgl.h"
#include "gps-ui-config.h"
#include "coordinate-display.h"
#include "../configui/config-save.h"
#include "../font/app-font.h"
#include "../i18n/i18n.h"
#include "gps-link-diag.h"
#include <cstring>

extern "C" {
LV_FONT_DECLARE(inclinometer_digits_72);
}

static lv_obj_t *gps_screen_lv,*gps_canvas_lv;
static lv_obj_t *title[4], *value[4], *detail[4], *satellites;
static int32_t gps_canvas_x,gps_canvas_y;

static lv_obj_t *label(int x,int y,const lv_font_t *font)
{
    auto obj=lv_label_create(gps_canvas_lv);
    lv_label_set_text(obj,"");
    lv_obj_set_style_text_color(obj,lv_color_hex(GPS_COLOR_LV),0);
    lv_obj_set_style_text_font(obj,font,0);
    lv_obj_align(obj,LV_ALIGN_CENTER,GPS_UI_X(x)-GPS_SP_W_LV/2,GPS_UI_Y(y)-GPS_SP_H_LV/2);
    return obj;
}

static void set_text(lv_obj_t *obj,const char *text)
{
    if(strcmp(lv_label_get_text(obj),text)) lv_label_set_text(obj,text);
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
    for(int i=0;i<2;i++){
        auto line=lv_obj_create(gps_canvas_lv);
        lv_obj_remove_style_all(line);
        lv_obj_set_size(line,i?2:GPS_UI_X(440),i?GPS_UI_Y(440):2);
        lv_obj_center(line);
        lv_obj_set_style_bg_color(line,lv_color_hex(0x124149),0);
        lv_obj_set_style_bg_opa(line,LV_OPA_COVER,0);
    }
    for(int i=0;i<4;i++){
        int x=i%2?360:120;
        title[i]=label(x,i<2?57:275,&app_font_28);
        value[i]=label(x,i<2?125:343,&lv_font_montserrat_48);
        detail[i]=label(x,i<2?188:410,i<2?&lv_font_montserrat_40:&lv_font_montserrat_28);
    }
    satellites=label(74,456,&lv_font_montserrat_18);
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
    for(int i=0;i<2;i++){
        CoordinateDisplay d(i?gps.latitude:gps.longitude,i!=0,gps.fix_valid);
        set_text(value[i],d.degrees);
        set_text(detail[i],d.minutes);
    }
    bool knots=config_save_get(CONFIG_SAVE_SPEED_UNIT)==KNOT;
    bool feet=config_save_get(CONFIG_SAVE_ALTITUDE_UNIT)==FEET;
    char buf[24];
    int speed=knots?gps.speed_kont:gps.speed;
    auto font=gps.speed_valid && speed>=0?&inclinometer_digits_72:&lv_font_montserrat_48;
    if(lv_obj_get_style_text_font(value[2],LV_PART_MAIN)!=font) lv_obj_set_style_text_font(value[2],font,0);
    snprintf(buf,sizeof buf,"%d",speed);
    set_text(value[2],gps.speed_valid?buf:"--");
    set_text(detail[2],knots?"KT":"KM/H");
    snprintf(buf,sizeof buf,"%d",feet?gps.altitude_feet:gps.altitude);
    set_text(value[3],gps.altitude_valid?buf:"--");
    set_text(detail[3],feet?"ft":"m");
    gps_link_status_t link{};
    gps_link_get_status(&link);
    snprintf(buf,sizeof buf,"GPS  %d",gps.gps_sat_num);
    set_text(satellites,link.locked?buf:"GPS  --");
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
