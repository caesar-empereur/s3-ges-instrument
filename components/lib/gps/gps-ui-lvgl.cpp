#include "gps-ui-lvgl.h"
#include "gps-ui-config.h"
#include "gps-link-diag.h"
#include "../configui/config-save.h"
#include "../font/app-font.h"
#include "../i18n/i18n.h"

#include <stdio.h>
#include <math.h>

static lv_obj_t * gps_screen_lv;
static lv_obj_t * gps_canvas_lv;
static lv_obj_t * gps_time_label_lv;
static lv_obj_t * mpu_temperature_label_lv;
static lv_obj_t * gps_sat_num_label_lv;
static lv_obj_t * beidou_sat_num_label_lv;
static lv_obj_t * gps_altitude_label_lv;
static lv_obj_t * gps_fix_label_lv;
static lv_obj_t * gps_longitude_label_lv;
static lv_obj_t * gps_latitude_label_lv;
static lv_obj_t * gps_speed_label_lv;
static lv_obj_t * gps_heading_label_lv;
static lv_obj_t * gps_warning_label_lv;
static int32_t gps_canvas_x;
static int32_t gps_canvas_y;

static lv_obj_t * create_gps_label(lv_obj_t * parent, int32_t x, int32_t y, uint32_t color)
{
    lv_obj_t * label = lv_label_create(parent);
    lv_obj_set_pos(label, x, y);
    lv_obj_set_style_text_font(label, &GPS_FONT_LV, 0);
    lv_obj_set_style_text_color(label, lv_color_hex(color), 0);
    lv_obj_set_style_bg_opa(label, LV_OPA_TRANSP, 0);
    return label;
}

static bool gps_use_knot(void)
{
    return config_save_get(CONFIG_SAVE_SPEED_UNIT) == KNOT;
}

static bool gps_use_feet(void)
{
    return config_save_get(CONFIG_SAVE_ALTITUDE_UNIT) == FEET;
}

static void gps_ui_lvgl_create(void)
{
    gps_screen_lv = lv_obj_create(NULL);
    lv_obj_remove_flag(gps_screen_lv, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(gps_screen_lv, GPS_SP_W_LV, GPS_SP_H_LV);
    lv_obj_set_style_bg_color(gps_screen_lv, lv_color_hex(GPS_BG_COLOR_LV), 0);
    lv_obj_set_style_bg_opa(gps_screen_lv, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(gps_screen_lv, 0, 0);
    lv_obj_set_style_pad_all(gps_screen_lv, 0, 0);

    gps_canvas_lv = lv_obj_create(gps_screen_lv);
    lv_obj_remove_style_all(gps_canvas_lv);
    lv_obj_set_size(gps_canvas_lv, GPS_SP_W_LV, GPS_SP_H_LV);
    lv_obj_set_pos(gps_canvas_lv, gps_canvas_x, gps_canvas_y);
    lv_obj_set_style_bg_color(gps_canvas_lv, lv_color_hex(GPS_BG_COLOR_LV), 0);
    lv_obj_set_style_bg_opa(gps_canvas_lv, LV_OPA_COVER, 0);
    lv_obj_remove_flag(gps_canvas_lv, LV_OBJ_FLAG_SCROLLABLE);

    gps_time_label_lv = create_gps_label(
        gps_canvas_lv, GPS_UI_X(20), GPS_UI_Y(80), GPS_COLOR_LV);
    mpu_temperature_label_lv = create_gps_label(
        gps_canvas_lv, GPS_UI_X(265), GPS_UI_Y(80), GPS_COLOR_LV);

    gps_sat_num_label_lv = create_gps_label(
        gps_canvas_lv, GPS_UI_X(20), GPS_UI_Y(145), GPS_COLOR_LV);
    beidou_sat_num_label_lv = create_gps_label(
        gps_canvas_lv, GPS_UI_X(265), GPS_UI_Y(145), GPS_COLOR_LV);

    gps_altitude_label_lv = create_gps_label(
        gps_canvas_lv, GPS_UI_X(20), GPS_UI_Y(210), GPS_COLOR_LV);
    gps_fix_label_lv = create_gps_label(
        gps_canvas_lv, GPS_UI_X(265), GPS_UI_Y(210), GPS_COLOR_LV);

    gps_longitude_label_lv = create_gps_label(
        gps_canvas_lv, GPS_UI_X(20), GPS_UI_Y(275), GPS_COLOR_LV);
    gps_latitude_label_lv = create_gps_label(
        gps_canvas_lv, GPS_UI_X(265), GPS_UI_Y(275), GPS_COLOR_LV);

    gps_speed_label_lv = create_gps_label(
        gps_canvas_lv, GPS_UI_X(20), GPS_UI_Y(340), GPS_COLOR_LV);
    gps_heading_label_lv = create_gps_label(
        gps_canvas_lv, GPS_UI_X(265), GPS_UI_Y(340), GPS_COLOR_LV);

    gps_warning_label_lv = create_gps_label(
        gps_canvas_lv, GPS_UI_X(20), GPS_UI_Y(425), GPS_WARNING_COLOR_LV);
    lv_obj_set_width(gps_warning_label_lv, GPS_SP_W_LV - 2 * GPS_UI_X(20));
    lv_label_set_long_mode(gps_warning_label_lv, LV_LABEL_LONG_MODE_SCROLL_CIRCULAR);
    lv_obj_set_style_text_align(gps_warning_label_lv, LV_TEXT_ALIGN_CENTER, 0);
}

static void gps_ui_update(gps_data_t gps_data, int32_t x, int32_t y)
{
    if(gps_screen_lv == NULL) {
        gps_ui_lvgl_create();
    }

    if(gps_canvas_x != x || gps_canvas_y != y) {
        gps_canvas_x = x;
        gps_canvas_y = y;
        lv_obj_set_pos(gps_canvas_lv, x, y);
    }

    const bool zh=i18n_get_language()==I18N_LANGUAGE_ZH_CN;
    lv_label_set_text(gps_time_label_lv,gps_data.utc_time[0] ? gps_data.utc_time : "--:--:--");
    char buf[72];
    if(isfinite(gps_data.mpu_temperature_c))
        snprintf(buf,sizeof buf,zh ? "温度: %.1f C" : "IMU: %.1f C",gps_data.mpu_temperature_c);
    else snprintf(buf,sizeof buf,"IMU: -- C");
    lv_label_set_text(mpu_temperature_label_lv,buf);
    lv_label_set_text_fmt(gps_sat_num_label_lv,zh ? "GPS卫星: %d" : "GPS: %d",gps_data.gps_sat_num);
    lv_label_set_text_fmt(beidou_sat_num_label_lv,zh ? "北斗卫星: %d" : "BeiDou: %d",gps_data.beidou_sat_num);
    if(gps_data.altitude_valid)
        lv_label_set_text_fmt(gps_altitude_label_lv,i18n_get(I18N_GPS_ALTITUDE_FMT),
            gps_use_feet()?gps_data.altitude_feet:gps_data.altitude,i18n_get(gps_use_feet()?I18N_FEET:I18N_METER));
    else lv_label_set_text(gps_altitude_label_lv,zh ? "GPS高度: --" : "GPS Alt: --");
    gps_link_status_t link{};
    gps_link_get_status(&link);
    lv_label_set_text_fmt(gps_fix_label_lv,"FIX: %s  SAT: %d",gps_data.fix_valid?"OK":"--",link.used_sat);
    if(gps_data.fix_valid){
        snprintf(buf,sizeof buf,zh ? "经度: %.5f" : "Lon: %.5f",gps_data.longitude);
        lv_label_set_text(gps_longitude_label_lv,buf);
        snprintf(buf,sizeof buf,zh ? "纬度: %.5f" : "Lat: %.5f",gps_data.latitude);
        lv_label_set_text(gps_latitude_label_lv,buf);
    }else{
        lv_label_set_text(gps_longitude_label_lv,zh ? "经度: --" : "Lon: --");
        lv_label_set_text(gps_latitude_label_lv,zh ? "纬度: --" : "Lat: --");
    }
    if(gps_data.speed_valid)
        lv_label_set_text_fmt(gps_speed_label_lv,i18n_get(I18N_GPS_SPEED_FMT),
            gps_use_knot()?gps_data.speed_kont:gps_data.speed,i18n_get(gps_use_knot()?I18N_KNOT:I18N_KM_PER_HOUR));
    else lv_label_set_text(gps_speed_label_lv,zh ? "GPS速度: --" : "GPS Speed: --");
    if(gps_data.heading_valid)
        lv_label_set_text_fmt(gps_heading_label_lv,i18n_get(I18N_GPS_HEADING_FMT),gps_data.heading);
    else lv_label_set_text(gps_heading_label_lv,zh ? "GPS航向: --" : "GPS Course: --");
    lv_label_set_text(gps_warning_label_lv,i18n_get(gps_data.fix_valid?I18N_GPS_CONNECTED:
        (link.locked?I18N_GPS_WARNING:I18N_NO_GPS_SIGNAL)));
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
