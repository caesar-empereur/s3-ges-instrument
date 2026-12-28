#include "gesture-lvgl.h"

#include "gesture-ui-config.h"
#include "horizon-draw-lvgl.h"
#include "lvgl_private.h"
#include "../BATTERY/battery-ui.h"
#include "../BATTERY/battery-config.h"
#include "../configui/config-save.h"
#include "../i18n/i18n.h"
#include "../font/app-font.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

LV_FONT_DECLARE(inclinometer_digits_72);

#define GES_DEG_TO_RAD 0.01745329251994329577f

typedef struct {
    float x;
    float y;
} point_f_t;

static const char * TAG = "ges_lvgl";
static lv_obj_t * gesScreenLvgl;
static lv_obj_t * bgSprAllHoriLvgl;
static void * bgSprAllHoriBufferLvgl;

/*
 * 直接送屏时两块 canvas 缓冲轮流绘制：一块交给送屏任务做 PPA 时，CPU 在另一块上画
 * 下一帧，绘制和送屏并行。第二块分配失败时退回单缓冲。
 * gesBufferBgTypeLvgl 记录每块缓冲上次画的背景类型，类型 2 切入时各自初始化圆外四角。
 */
#define GES_CANVAS_BUFFER_COUNT 2
static void * gesCanvasBuffersLvgl[GES_CANVAS_BUFFER_COUNT];
static uint8_t gesCanvasBufferCountLvgl;
static uint8_t gesDrawBufferIndexLvgl;
static horizon_tiles_t tiles[GES_CANVAS_BUFFER_COUNT];
static horizon_tiles_t *drawing_tiles;
const horizon_tiles_t *gesture_tiles_for(const uint16_t *frame)
{
    for(int i=0;i<GES_CANVAS_BUFFER_COUNT;i++)
        if(frame==gesCanvasBuffersLvgl[i] && tiles[i].groups) return &tiles[i];
    return NULL;
}

// Canvas tasks are queued until lv_canvas_finish_layer. Restore the previous
// overlay on reuse and transfer both old and new footprints to the panel.
static void mark_overlay(horizon_tiles_t *t,lv_draw_task_t *first)
{
    for(lv_draw_task_t *task=first;task;task=task->next){
        lv_area_t a=task->_real_area;
        int x1=LV_MAX(0,LV_MAX(a.x1-2,task->clip_area.x1));
        int x2=LV_MIN(479,LV_MIN(a.x2+2,task->clip_area.x2));
        int y1=LV_MAX(0,LV_MAX(a.y1-2,task->clip_area.y1));
        int y2=LV_MIN(479,LV_MIN(a.y2+2,task->clip_area.y2));
        if(x1>x2 || y1>y2) continue;
        uint32_t mask=(~0u<<(x1/16)) & ((2u<<(x2/16))-1);
        for(int r=y1/12;r<=y2/12;r++){
            t->sky[r]&=~mask;
            t->ground[r]&=~mask;
            t->fixed[r]&=~mask;
        }
    }
}

static int16_t gesBufferBgTypeLvgl[GES_CANVAS_BUFFER_COUNT];
static int32_t ges_x;
static int32_t ges_y;
static ges_data_t lastGesDataLvgl;
static bool hasLastGesDataLvgl;
static uint32_t lastBatteryRevision;
static uint32_t lastBatteryAnimationFrame;
static battery_status_t frameBatteryStatus;
static int16_t lastBgTypeLvgl;
static uint8_t lastSpeedUnitLvgl = 0xff;
static uint8_t lastAltitudeUnitLvgl = 0xff;

/*
 * 直接送屏模式：canvas 隐藏（LVGL 不再把它贴进渲染缓冲），由调用方取走整块 canvas
 * 直接提交到屏幕。overlay 文字（帧率）此时画进 canvas 顶部。
 */
static bool gesDirectPresentLvgl;
static bool gesFrameDirtyLvgl;
static bool gesOverlayDirtyLvgl;
static uint8_t layout_preview;
uint8_t ges_layout_preview(void) { return layout_preview; }
uint8_t ges_layout_type(void) {
    return layout_preview ? layout_preview : config_save_get(CONFIG_SAVE_ATTITUDE_TYPE);
}
void ges_layout_set_preview(uint8_t type) {
    if(type!=0 && type!=2 && type!=3) return;
    layout_preview=type;
    gesOverlayDirtyLvgl=true;
}
static void dismiss_layout(lv_event_t *event) {
    (void)event;
    if(layout_preview) ges_layout_set_preview(0);
}
static char gesOverlayTextLvgl[40];

static int32_t line_width(int32_t rate)
{
    return LV_MAX(1, (int32_t)(GES_LINE_W_LV * rate));
}

static const lv_font_t * font_small(void)
{
    return GES_SP_MIN_LV <= 300 ? &lv_font_montserrat_14 : &lv_font_montserrat_18;
}

static const lv_font_t * font_medium(void)
{
    return GES_SP_MIN_LV <= 300 ? &lv_font_montserrat_18 : &lv_font_montserrat_22;
}

static int16_t normalize_yaw(int16_t yaw)
{
    /* 传感器航向可能小于 0 或大于 360，UI 统一显示为 0~359 度。 */
    int32_t value = yaw % 360;
    return value < 0 ? value + 360 : value;
}

static int32_t floor_multiple(int32_t value, int32_t gap)
{
    int32_t remainder = value % gap;
    if(remainder < 0) {
        remainder += gap;
    }
    return value - remainder;
}

static int32_t heading_delta(int32_t heading, int32_t yaw)
{
    int32_t delta = (heading - yaw + 540) % 360 - 180;
    return delta;
}

/* 有浮点姿态时用浮点值绘制，地平线和俯仰刻度可以亚度级平滑移动。 */
static float ges_roll_deg(const ges_data_t * data)
{
    return data->attitude_float_valid ? data->roll_f : (float)data->roll;
}

static float ges_pitch_deg(const ges_data_t * data)
{
    return data->attitude_float_valid ? data->pitch_f : (float)data->pitch;
}

/* 姿态变化小于该值（度）时不重画，避免静止时因极小噪声反复整屏刷新。 */
#define GES_REDRAW_ANGLE_EPS 0.05f

static bool ges_angle_changed(float a, float b)
{
    return fabsf(a - b) >= GES_REDRAW_ANGLE_EPS;
}

static bool ges_gps_info_changed(const ges_data_t * a, const ges_data_t * b)
{
    return a->gps_fix_valid != b->gps_fix_valid ||
           a->gps_speed_valid != b->gps_speed_valid || a->gps_altitude_valid != b->gps_altitude_valid ||
           a->gps_sat_num != b->gps_sat_num ||
           a->beidou_sat_num != b->beidou_sat_num ||
           a->gps_latitude != b->gps_latitude ||
           a->gps_longitude != b->gps_longitude;
}

static bool ges_data_changed(const ges_data_t * a, const ges_data_t * b)
{
    return ges_gps_info_changed(a, b) ||
           a->roll != b->roll || a->pitch != b->pitch || a->yaw != b->yaw ||
           a->air_speed != b->air_speed || a->ground_speed != b->ground_speed ||
           a->altitude != b->altitude || a->air_speed_kont != b->air_speed_kont ||
           a->altitude_feet != b->altitude_feet ||
           a->attitude_float_valid != b->attitude_float_valid ||
           a->attitude_status != b->attitude_status ||
           ges_angle_changed(ges_roll_deg(a), ges_roll_deg(b)) ||
           ges_angle_changed(ges_pitch_deg(a), ges_pitch_deg(b));
}

static lv_area_t intersect_area(lv_area_t a, lv_area_t b)
{
    return (lv_area_t) {
        .x1 = LV_MAX(a.x1, b.x1),
        .y1 = LV_MAX(a.y1, b.y1),
        .x2 = LV_MIN(a.x2, b.x2),
        .y2 = LV_MIN(a.y2, b.y2),
    };
}

static lv_point_precise_t precise_point(float x, float y)
{
    return (lv_point_precise_t) {.x = x, .y = y};
}

static point_f_t rotate_about_center(point_f_t point, float angle_deg)
{
    /* 所有俯仰刻度围绕屏幕中心旋转，正 roll 对应顺时针旋转。 */
    float angle = angle_deg * GES_DEG_TO_RAD;
    float dx = point.x - GES_SP_CENTER_X_LV;
    float dy = point.y - GES_SP_CENTER_Y_LV;
    return (point_f_t) {
        .x = GES_SP_CENTER_X_LV + dx * cosf(angle) - dy * sinf(angle),
        .y = GES_SP_CENTER_Y_LV + dx * sinf(angle) + dy * cosf(angle),
    };
}

static point_f_t heading_point(float radius, float angle_deg)
{
    /* 把相对当前航向的角度换算到底部圆形罗盘上的像素坐标。 */
    float angle = angle_deg * GES_DEG_TO_RAD;
    return (point_f_t) {
        .x = GES_SP_CENTER_X_LV + radius * sinf(angle),
        .y = YAW_ROTATE_SP_CENTER_Y_LV - radius * cosf(angle),
    };
}

/*
 * 刻度线不画圆头：软件渲染时每个圆头都是一次带抗锯齿的圆形填充，
 * 姿态页每帧约 70 条刻度线，圆头开销很大，而 2~4px 线宽的圆头几乎看不出来。
 * 只有中间固定的飞机基准线保留圆头（使用 draw_line_round）。
 */
static void draw_line_ex(lv_layer_t * layer, point_f_t p1, point_f_t p2,
                         lv_color_t color, int32_t width, bool round);

static void draw_line(lv_layer_t * layer, point_f_t p1, point_f_t p2,
                      lv_color_t color, int32_t width)
{
    draw_line_ex(layer, p1, p2, color, width, false);
}

static void draw_line_round(lv_layer_t * layer, point_f_t p1, point_f_t p2,
                            lv_color_t color, int32_t width)
{
    draw_line_ex(layer, p1, p2, color, width, true);
}

static void draw_line_ex(lv_layer_t * layer, point_f_t p1, point_f_t p2,
                         lv_color_t color, int32_t width, bool round)
{
    lv_draw_line_dsc_t dsc;
    lv_draw_line_dsc_init(&dsc);
    dsc.p1 = precise_point(p1.x, p1.y);
    dsc.p2 = precise_point(p2.x, p2.y);
    dsc.color = color;
    dsc.width = width;
    dsc.opa = LV_OPA_COVER;
    dsc.round_start = round ? 1 : 0;
    dsc.round_end = round ? 1 : 0;
    lv_draw_line(layer, &dsc);
}

static void draw_triangle(lv_layer_t * layer, point_f_t p0, point_f_t p1,
                          point_f_t p2, lv_color_t color)
{
    lv_draw_triangle_dsc_t dsc;
    lv_draw_triangle_dsc_init(&dsc);
    dsc.p[0] = precise_point(p0.x, p0.y);
    dsc.p[1] = precise_point(p1.x, p1.y);
    dsc.p[2] = precise_point(p2.x, p2.y);
    dsc.color = color;
    dsc.opa = LV_OPA_COVER;
    lv_draw_triangle(layer, &dsc);
}

static void draw_rect(lv_layer_t * layer, lv_area_t area, lv_color_t fill,
                      lv_color_t border, int32_t border_width)
{
    lv_draw_rect_dsc_t dsc;
    lv_draw_rect_dsc_init(&dsc);
    dsc.bg_color = fill;
    dsc.bg_opa = LV_OPA_COVER;
    dsc.border_color = border;
    dsc.border_width = border_width;
    dsc.border_opa = border_width > 0 ? LV_OPA_COVER : LV_OPA_TRANSP;
    dsc.border_side = LV_BORDER_SIDE_FULL;
    lv_draw_rect(layer, &dsc, &area);
}

static void draw_circle(lv_layer_t * layer, point_f_t center, int32_t radius,
                        lv_color_t fill)
{
    lv_draw_rect_dsc_t dsc;
    lv_draw_rect_dsc_init(&dsc);
    dsc.bg_color = fill;
    dsc.bg_opa = LV_OPA_COVER;
    dsc.radius = LV_RADIUS_CIRCLE;
    lv_area_t area = {
        center.x - radius, center.y - radius,
        center.x + radius, center.y + radius,
    };
    lv_draw_rect(layer, &dsc, &area);
}

static lv_point_t measure_text(const char * text, const lv_font_t * font)
{
    lv_point_t size;
    lv_text_get_size(&size, text, font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    return size;
}

static void draw_label_center(lv_layer_t * layer, const char * text, point_f_t center,
                              const lv_font_t * font, lv_color_t color)
{
    lv_point_t size = measure_text(text, font);
    lv_draw_label_dsc_t dsc;
    lv_draw_label_dsc_init(&dsc);
    dsc.text = text;
    dsc.font = font;
    dsc.color = color;
    dsc.opa = LV_OPA_COVER;
    dsc.align = LV_TEXT_ALIGN_CENTER;
    dsc.text_local = 1;
    lv_area_t area = {
        center.x - size.x / 2,
        center.y - size.y / 2,
        center.x + (size.x + 1) / 2,
        center.y + (size.y + 1) / 2,
    };
    lv_draw_label(layer, &dsc, &area);
}

static void draw_label_aligned(lv_layer_t * layer, const char * text, lv_area_t area,
                               const lv_font_t * font, lv_color_t color,
                               lv_text_align_t align)
{
    lv_point_t size = measure_text(text, font);
    lv_draw_label_dsc_t dsc;
    lv_draw_label_dsc_init(&dsc);
    dsc.text = text;
    dsc.font = font;
    dsc.color = color;
    dsc.opa = LV_OPA_COVER;
    dsc.align = align;
    dsc.text_local = 1;
    area.y1 += (lv_area_get_height(&area) - size.y) / 2;
    area.y2 = area.y1 + size.y;
    lv_draw_label(layer, &dsc, &area);
}

static void draw_value_box(lv_layer_t * layer, int32_t x, int32_t center_y,
                           int32_t width, int32_t height, int32_t value, bool valid,
                           const lv_font_t * font, lv_text_align_t align,
                           lv_color_t bg_color, lv_color_t text_color)
{
    lv_area_t area = {
        x, center_y - height / 2,
        x + width - 1, center_y + height / 2,
    };
    draw_rect(layer, area, bg_color,
              lv_color_hex(GES_COLOR_BORDER_LV), line_width(1));
    char text[12];
    if(valid) snprintf(text, sizeof(text), "%ld", (long)value);
    else strcpy(text,"--");
    lv_area_t text_area = {
        x + GES_TEXT_PAD_LV, area.y1,
        x + width - GES_TEXT_PAD_LV, area.y2,
    };
    draw_label_aligned(layer, text, text_area, font, text_color, align);
}

/*
 * 绘制顶部或底部的固定航向数值框。yawType 与原 moveYaw() 一致：
 * 1 表示屏幕顶部数值框，2 表示底部航向罗盘数值框。
 */
static void moveYawLvgl(lv_layer_t * layer, int32_t yaw, int16_t uiType,
                        int16_t yawType)
{
    int32_t center_y = yawType == 1 ?
        GES_SP_H_LV * 0.041667 : YAW_ROTATE_SP_FLOAT_Y_LV;
    draw_value_box(layer, GES_SP_CENTER_X_LV - TWO_SP_WIDTH_LV * 0.5,
                   center_y, TWO_SP_WIDTH_LV, TWO_SP_FLOAT_H_LV(0),
                   yaw, true, font_medium(), LV_TEXT_ALIGN_CENTER,
                   uiType == 1 ? lv_color_black() : lv_color_hex(YAW_SP_NUM_TEXT_BG_COLOR_LV),
                   lv_color_hex(YAW_SP_NUM_TEXT_COLOR_LV));
}

/*
 * 原 GFX 版本通过滚动 Sprite 移动左右刻度；LVGL 版本每帧按当前值
 * 重新计算刻度位置，视觉效果和数值方向与原 move 函数保持一致。
 */
static void drawTapeTicks(lv_layer_t * layer, int32_t value, bool right,
                          lv_color_t scale_color, lv_color_t text_color)
{
    int32_t center_y = TWO_SP_CENTER_Y_LV;
    int32_t range = (TWO_SP_SCALE_BOTTOM_LV - TWO_SP_SCALE_TOP_LV) * 0.5 +
                    TWO_SP_BIG_SCALE_GAP_LV;
    int32_t first = floor_multiple(value - range, TWO_SP_SMALL_SCALE_GAP_LV);

    for(int32_t tick = first; tick <= value + range; tick += TWO_SP_SMALL_SCALE_GAP_LV) {
        int32_t y = center_y + value - tick;
        if(y < TWO_SP_SCALE_TOP_LV || y > TWO_SP_SCALE_BOTTOM_LV) {
            continue;
        }

        bool is_big_scale = floor_multiple(tick, TWO_SP_BIG_SCALE_GAP_LV) == tick;
        int32_t scale_w = is_big_scale ?
            TWO_SP_BIG_SCALE_WIDTH_LV : TWO_SP_SMALL_SCALE_WIDTH_LV;
        point_f_t start = right ?
            (point_f_t){GES_SP_W_LV - TWO_SP_WIDTH_LV, y} :
            (point_f_t){TWO_SP_WIDTH_LV - scale_w, y};
        point_f_t end = right ?
            (point_f_t){GES_SP_W_LV - TWO_SP_WIDTH_LV + scale_w, y} :
            (point_f_t){TWO_SP_WIDTH_LV, y};
        draw_line(layer, start, end, scale_color,
                  is_big_scale ? line_width(2) : line_width(1));

        if(is_big_scale) {
            char text[12];
            snprintf(text, sizeof(text), "%ld", (long)tick);
            lv_point_t text_size = measure_text(text, font_small());
            float text_x = right ?
                GES_SP_W_LV - TWO_SP_WIDTH_LV + scale_w +
                    GES_TEXT_PAD_LV + text_size.x * 0.5 :
                TWO_SP_WIDTH_LV - scale_w -
                    GES_TEXT_PAD_LV - text_size.x * 0.5;
            draw_label_center(layer, text, (point_f_t){text_x, y}, font_small(), text_color);
        }
    }

}

// On the GPS-free board both tapes normally stay at zero. Use the same
// antialiased mask as the roll scale. GS3 retains its entire side panels.
static void drawZeroTapeTicks(lv_layer_t * layer, lv_color_t color)
{
    drawTapeTicks(layer, 0, false, color, color);
    drawTapeTicks(layer, 0, true, color, color);
}

static void moveTwoSpGraphLvgl(lv_layer_t * layer, int32_t value, bool right,
                               int16_t uiType, bool cached, bool valid)
{
    if(!cached) {
        drawTapeTicks(layer, value, right, lv_color_hex(TWO_SP_SCALE_LINE_COLOR_LV),
                      lv_color_hex(TWO_SP_SCALE_TEXT_COLOR_LV));
    }
    int32_t center_y = TWO_SP_CENTER_Y_LV;
    draw_value_box(layer, right ? GES_SP_W_LV - TWO_SP_WIDTH_LV : 0,
                   center_y, TWO_SP_WIDTH_LV, TWO_SP_FLOAT_H_LV(0),
                   value, valid, font_medium(),
                   right ? LV_TEXT_ALIGN_LEFT : LV_TEXT_ALIGN_RIGHT,
                   uiType == 1 ? lv_color_black() : lv_color_hex(TWO_SP_FLOAT_BG_COLOR_LV),
                   lv_color_hex(TWO_SP_FLOAT_TEXT_COLOR_LV));
}

static void moveAirSpeedGraphLvgl(lv_layer_t * layer, int32_t air_speed_now,
                                  int16_t uiType, bool cached, bool valid)
{
    moveTwoSpGraphLvgl(layer, air_speed_now, false, uiType, cached, valid);
}

static void moveAltitudeGraphLvgl(lv_layer_t * layer, int32_t altitude_now,
                                  int16_t uiType, bool cached, bool valid)
{
    moveTwoSpGraphLvgl(layer, altitude_now, true, uiType, cached, valid);
}

static bool gesture_use_knot(void)
{
    return config_save_get(CONFIG_SAVE_SPEED_UNIT) == KNOT;
}

static bool gesture_use_feet(void)
{
    return config_save_get(CONFIG_SAVE_ALTITUDE_UNIT) == FEET;
}

/*
 * 绘制随 pitch 上下移动、随 roll 旋转的地平俯仰刻度。
 * 外层 clip 会限制旋转后的刻度，不让它覆盖左右滚动条和底部航向罗盘。
 */
static void moveHoriSpLvgl(lv_layer_t * layer, const ges_data_t * ges_data)
{
    const float roll_deg = ges_roll_deg(ges_data);
    const float pitch_deg = ges_pitch_deg(ges_data);
    lv_color_t mark = lv_color_hex(HORI_SP_COLOR_LV);
    for(int32_t pitch_mark = -90; pitch_mark <= 90; pitch_mark += 5) {
        float y = GES_SP_CENTER_Y_LV +
                  (pitch_deg - pitch_mark) * HORI_SP_SCALE_PIX_RATE_LV;
        if(y < HORI_SP_SCROLL_TOP_LV || y > HORI_SP_SCROLL_BOTTOM_LV) {
            continue;
        }

        bool is_big_scale = (pitch_mark % 10) == 0;
        point_f_t left_outer = rotate_about_center(
            (point_f_t){GES_SP_CENTER_X_LV - HORI_SP_SCALE_OUTER_X_LV, y}, roll_deg);
        point_f_t left_inner = rotate_about_center(
            (point_f_t){GES_SP_CENTER_X_LV - HORI_SP_SCALE_INNER_X_LV, y}, roll_deg);
        point_f_t right_inner = rotate_about_center(
            (point_f_t){GES_SP_CENTER_X_LV + HORI_SP_SCALE_INNER_X_LV, y}, roll_deg);
        point_f_t right_outer = rotate_about_center(
            (point_f_t){GES_SP_CENTER_X_LV + HORI_SP_SCALE_OUTER_X_LV, y}, roll_deg);
        draw_line(layer, left_outer, left_inner, mark, is_big_scale ? line_width(2) : line_width(1));
        draw_line(layer, right_inner, right_outer, mark, is_big_scale ? line_width(2) : line_width(1));

        if(is_big_scale) {
            char text[8];
            snprintf(text, sizeof(text), "%ld", (long)pitch_mark);
            point_f_t left_text = rotate_about_center(
                (point_f_t){GES_SP_CENTER_X_LV - HORI_SP_SCALE_TEXT_X_LV, y}, roll_deg);
            point_f_t right_text = rotate_about_center(
                (point_f_t){GES_SP_CENTER_X_LV + HORI_SP_SCALE_TEXT_X_LV, y}, roll_deg);
            draw_label_center(layer, text, left_text, font_small(), mark);
            draw_label_center(layer, text, right_text, font_small(), mark);
        }
    }

#if !ROLL_SCALE_SHOW_LV
    /* 顶部皇冠刻度与地平刻度一起旋转，但仍受中间区域裁剪（开启固定横滚刻度时不再画）。 */
    for(int32_t angle = -30; angle <= 30; angle += 10) {
        float rad = angle * GES_DEG_TO_RAD;
        point_f_t outer = {
            GES_SP_CENTER_X_LV + HORI_SP_CROWN_RADIUS_LV * sinf(rad),
            HORI_SP_CROWN_CENTER_Y_LV - HORI_SP_CROWN_RADIUS_LV * cosf(rad),
        };
        point_f_t inner = {
            GES_SP_CENTER_X_LV +
                (HORI_SP_CROWN_RADIUS_LV - HORI_SP_CROWN_SCALE_H_LV) * sinf(rad),
            HORI_SP_CROWN_CENTER_Y_LV -
                (HORI_SP_CROWN_RADIUS_LV - HORI_SP_CROWN_SCALE_H_LV) * cosf(rad),
        };
        draw_line(layer, rotate_about_center(outer, roll_deg),
                  rotate_about_center(inner, roll_deg), mark, line_width(2));
    }
#endif
}

/* 以横滚刻度圆心为原点，angle_deg 为相对正上方的角度（正值向右/顺时针）。 */
static point_f_t roll_scale_point(float radius, float angle_deg)
{
    float angle = angle_deg * GES_DEG_TO_RAD;
    return (point_f_t) {
        .x = GES_SP_CENTER_X_LV + radius * sinf(angle),
        .y = ROLL_SCALE_CENTER_Y_LV - radius * cosf(angle),
    };
}

/*
 * 顶部横滚刻度：弧线和刻度固定不动，红色三角指针沿弧线滑动指示当前 roll。
 * 指针跟地平俯仰刻度同向转动（正 roll 向右），超出 ±60° 时停在刻度端点。
 */
/* 横滚刻度的固定部分：弧线、刻度线、刻度数字（只在生成静态图层缓存时画一次）。 */
static void drawRollScaleStaticLvgl(lv_layer_t * layer, lv_color_t scale_color)
{
    static const int8_t marks[] = {-60, -45, -30, -20, -10, 0, 10, 20, 30, 45, 60};
    const float radius = ROLL_SCALE_RADIUS_LV;
    const int32_t arc_width = ROLL_SCALE_ARC_W_LV;

    lv_draw_arc_dsc_t arc;
    lv_draw_arc_dsc_init(&arc);
    arc.color = scale_color;
    arc.opa = LV_OPA_COVER;
    arc.width = arc_width;
    arc.center.x = (int32_t)lroundf(GES_SP_CENTER_X_LV);
    arc.center.y = (int32_t)lroundf(ROLL_SCALE_CENTER_Y_LV);
    /* radius 是外半径：让线宽居中落在 radius 上。 */
    arc.radius = (uint16_t)lroundf(radius + arc_width * 0.5f);
    /* LVGL 角度 0° 在 3 点钟方向、顺时针增加，正上方是 270°。 */
    arc.start_angle = 270 - ROLL_SCALE_MAX_DEG_LV;
    arc.end_angle = 270 + ROLL_SCALE_MAX_DEG_LV;
    arc.rounded = 0;
    lv_draw_arc(layer, &arc);

    for(size_t i = 0; i < sizeof(marks) / sizeof(marks[0]); i++) {
        int32_t mark = marks[i];
        bool is_big = (mark % 30) == 0;
        float len = is_big ? ROLL_SCALE_BIG_LEN_LV : ROLL_SCALE_SMALL_LEN_LV;
        draw_line(layer, roll_scale_point(radius, mark), roll_scale_point(radius + len, mark),
                  scale_color, is_big ? ROLL_SCALE_BIG_W_LV : ROLL_SCALE_SMALL_W_LV);
        if(is_big) {
            char text[8];
            snprintf(text, sizeof(text), "%ld", (long)(mark < 0 ? -mark : mark));
            lv_point_t size = measure_text(text, font_small());
            float text_r = radius + ROLL_SCALE_BIG_LEN_LV + ROLL_SCALE_TEXT_GAP_LV +
                           LV_MAX(size.x, size.y) * 0.5f;
            draw_label_center(layer, text, roll_scale_point(text_r, mark),
                              font_small(), scale_color);
        }
    }
}

/* 横滚刻度的动态部分：随 roll 滑动的红色指针和横滚角数值，每帧画。 */
static void drawRollPointerLvgl(lv_layer_t * layer, float roll_deg)
{
    const lv_color_t scale_color = lv_color_hex(ROLL_SCALE_COLOR_LV);
    const float radius = ROLL_SCALE_RADIUS_LV;
    const int32_t arc_width = ROLL_SCALE_ARC_W_LV;

    /* 红色三角指针：尖端贴着弧线内侧指向刻度，底边朝向圆心。 */
    float pointer_deg = roll_deg;
    if(pointer_deg > ROLL_SCALE_MAX_DEG_LV) pointer_deg = ROLL_SCALE_MAX_DEG_LV;
    if(pointer_deg < -ROLL_SCALE_MAX_DEG_LV) pointer_deg = -ROLL_SCALE_MAX_DEG_LV;
    float tip_r = radius - arc_width;
    float base_r = tip_r - ROLL_POINTER_H_LV;
    float half_w_deg = (ROLL_POINTER_W_LV * 0.5f / base_r) / GES_DEG_TO_RAD;
    draw_triangle(layer,
                  roll_scale_point(tip_r, pointer_deg),
                  roll_scale_point(base_r, pointer_deg - half_w_deg),
                  roll_scale_point(base_r, pointer_deg + half_w_deg),
                  lv_color_hex(ROLL_POINTER_COLOR_LV));

    /* 指针下方显示当前横滚角（整数度）。 */
    char value[12];
    snprintf(value, sizeof(value), "%ld\xC2\xB0", (long)lroundf(roll_deg));
    draw_label_center(layer, value, (point_f_t){GES_SP_CENTER_X_LV, ROLL_VALUE_Y_LV},
                      font_medium(), scale_color);
}

/* 把经纬度格式化成固定小数位（GPS_INFO_COORD_DECIMALS_LV），不依赖 printf 的浮点支持。 */
static void format_coordinate(char * buffer, size_t size, const char * prefix, float value)
{
    static const uint32_t scales[] = {1UL, 10UL, 100UL, 1000UL, 10000UL, 100000UL};
    const uint32_t decimals = GPS_INFO_COORD_DECIMALS_LV;
    const uint32_t scale = scales[decimals];
    bool negative = value < 0.0f;
    float magnitude = negative ? -value : value;
    uint32_t scaled = (uint32_t)lroundf(magnitude * (float)scale);
    snprintf(buffer, size, "%s%s%lu.%0*lu", prefix, negative ? "-" : "",
             (unsigned long)(scaled / scale), (int)decimals, (unsigned long)(scaled % scale));
}

/*
 * 顶部 GPS 信息：
 *   左侧第二行 BDST（北斗卫星数），第三行 GPST（GPS 卫星数）。
 *   右侧同两行分别显示 LON（经度）和 LAT（纬度）。
 *   顶部航向框左边 LNAV，右边 ANAV。
 * 标题一直显示，数值只在 GPS 定位有效时显示。
 */
static void drawGpsInfoText(lv_layer_t * layer, const ges_data_t * data, bool fix, lv_color_t color)
{
    const lv_font_t * font = font_small();
    const int32_t half_h = (int32_t)(lv_font_get_line_height(font) / 2 + 1);
    const int32_t left = (int32_t)GPS_INFO_MARGIN_X_LV;
    const int32_t right = (int32_t)(GES_SP_W_LV - GPS_INFO_RIGHT_MARGIN_X_LV) - 1;
    const int32_t y1 = (int32_t)GPS_INFO_LINE2_Y_LV;
    const int32_t y2 = (int32_t)GPS_INFO_LINE3_Y_LV;
    char text[32];

    /* 左侧：卫星数使用第二、第三行。 */
    if(fix) snprintf(text, sizeof(text), "BDST: %d", (int)data->beidou_sat_num);
    else snprintf(text, sizeof(text), "BDST:");
    draw_label_aligned(layer, text, (lv_area_t){left, y1 - half_h, right, y1 + half_h},
                       font, color, LV_TEXT_ALIGN_LEFT);
    if(fix) snprintf(text, sizeof(text), "GPST: %d", (int)data->gps_sat_num);
    else snprintf(text, sizeof(text), "GPST:");
    draw_label_aligned(layer, text, (lv_area_t){left, y2 - half_h, right, y2 + half_h},
                       font, color, LV_TEXT_ALIGN_LEFT);

    /* 右侧：经纬度分别与 BDST、GPST 保持在同一水平行。 */
    char lon_text[24];
    char lat_text[24];
    if(fix) {
        format_coordinate(lon_text, sizeof(lon_text), "LON:", data->gps_longitude);
        format_coordinate(lat_text, sizeof(lat_text), "LAT:", data->gps_latitude);
    }
    else {
        snprintf(lon_text, sizeof(lon_text), "LON:");
        snprintf(lat_text, sizeof(lat_text), "LAT:");
    }
    const int32_t col_w = LV_MAX(measure_text(lon_text, font).x,
                                 measure_text(lat_text, font).x);
    const int32_t col_x = LV_MIN((int32_t)GPS_INFO_RIGHT_COL_X_LV,
                                 right - col_w + 1);
    draw_label_aligned(layer, lon_text, (lv_area_t){col_x, y1 - half_h, right, y1 + half_h},
                       font, color, LV_TEXT_ALIGN_LEFT);
    draw_label_aligned(layer, lat_text, (lv_area_t){col_x, y2 - half_h, right, y2 + half_h},
                       font, color, LV_TEXT_ALIGN_LEFT);
}

/* 没有定位时只显示四个标题，内容固定，进静态图层缓存（组 STATIC_GROUP_GPS_NOFIX）。 */
static void drawGpsNoFixStaticLvgl(lv_layer_t * layer, lv_color_t color)
{
    drawGpsInfoText(layer, NULL, false, color);
}

/* 顶部航向数值框两侧保留 LNAV / ANAV，固定内容进入静态缓存。 */
static void drawNavTagsStaticLvgl(lv_layer_t * layer, lv_color_t color)
{
    const int32_t left = (int32_t)GPS_INFO_MARGIN_X_LV;
    const lv_font_t * nav_font = GPS_INFO_NAV_FONT_LV;
    const int32_t nav_half_h = (int32_t)(lv_font_get_line_height(nav_font) / 2 + 1);
    const int32_t box_left = (int32_t)(GES_SP_CENTER_X_LV - TWO_SP_WIDTH_LV * 0.5);
    const int32_t box_right = (int32_t)(GES_SP_CENTER_X_LV + TWO_SP_WIDTH_LV * 0.5);
    const int32_t nav_gap = (int32_t)GPS_INFO_NAV_GAP_LV;
    const int32_t nav_y = (int32_t)GPS_INFO_NAV_Y_LV;
    draw_label_aligned(layer, "LNAV",
                       (lv_area_t){left, nav_y - nav_half_h, box_left - nav_gap, nav_y + nav_half_h},
                       nav_font, color, LV_TEXT_ALIGN_RIGHT);
    draw_label_aligned(layer, "ANAV",
                       (lv_area_t){box_right + nav_gap, nav_y - nav_half_h, GES_SP_W_LV - 1, nav_y + nav_half_h},
                       nav_font, color, LV_TEXT_ALIGN_LEFT);
}

/* 绘制固定在屏幕中心、不跟随传感器旋转的飞机姿态基准线。 */
static void drawMidHoriLineLvgl(lv_layer_t * layer)
{
    lv_color_t fixed = lv_color_hex(HORI_SP_H_LINE_COLOR_LV);
    int32_t fixed_width = LV_MAX(1, line_width(3) / 2);
    float left_outer = GES_SP_CENTER_X_LV - HORI_SP_H_LINE_W_LV;
    float left_inner = GES_SP_CENTER_X_LV - HORI_SP_H_LINE_GAP_LV;
    float right_inner = GES_SP_CENTER_X_LV + HORI_SP_H_LINE_GAP_LV;
    float right_outer = GES_SP_CENTER_X_LV + HORI_SP_H_LINE_W_LV;
    draw_line_round(layer, (point_f_t){left_outer, GES_SP_CENTER_Y_LV},
              (point_f_t){left_inner, GES_SP_CENTER_Y_LV}, fixed, fixed_width);
    draw_line_round(layer, (point_f_t){right_inner, GES_SP_CENTER_Y_LV},
              (point_f_t){right_outer, GES_SP_CENTER_Y_LV}, fixed, fixed_width);
    draw_line_round(layer, (point_f_t){left_inner, GES_SP_CENTER_Y_LV},
              (point_f_t){GES_SP_CENTER_X_LV, GES_SP_CENTER_Y_LV + HORI_SP_H_LINE_H_LV},
              fixed, fixed_width);
    draw_line_round(layer, (point_f_t){right_inner, GES_SP_CENTER_Y_LV},
              (point_f_t){GES_SP_CENTER_X_LV, GES_SP_CENTER_Y_LV + HORI_SP_H_LINE_H_LV},
              fixed, fixed_width);
}

/*
 * 绘制底部航向罗盘。刻度相对 yaw 反向移动，使屏幕中间始终对应当前航向。
 * bgType == 3 时绘制原 UI 使用的深灰罗盘底色，其余模式保持透明。
 */
static void drawYawRotateSpLvgl(lv_layer_t * layer, int32_t yaw, int16_t bgType)
{
    lv_color_t scale_color = lv_color_hex(YAW_SP_SCALE_LINE_COLOR_LV);
    lv_color_t text_color = lv_color_hex(YAW_SP_SCALE_TEXT_COLOR_LV);
    if(bgType == 3) {
        draw_circle(layer, (point_f_t){GES_SP_CENTER_X_LV, YAW_ROTATE_SP_CENTER_Y_LV},
                    YAW_ROTATE_SP_RADIUS_LV, lv_color_hex(YAW_SP_BG_COLOR_LV));
    }

    for(int32_t heading = 0; heading < 360; heading += 6) {
        int32_t delta = heading_delta(heading, yaw);
        if(abs(delta) > 72) {
            continue;
        }

        bool is_big_scale = (heading % 30) == 0;
        float scale_h = is_big_scale ?
            YAW_ROTATE_SP_BIG_SCALE_H_LV : YAW_ROTATE_SP_SMALL_SCALE_H_LV;
        draw_line(layer, heading_point(YAW_ROTATE_SP_RADIUS_LV, delta),
                  heading_point(YAW_ROTATE_SP_RADIUS_LV - scale_h, delta),
                   scale_color, is_big_scale ? line_width(2) : line_width(1));

        if(is_big_scale) {
            char number[4];
            const char * text = number;
            const lv_font_t * font = font_small();
            if(heading == 0) text = "N";
            else if(heading == 90) text = "E";
            else if(heading == 180) text = "S";
            else if(heading == 270) text = "W";
            else snprintf(number, sizeof(number), "%ld", (long)heading);
            if(text != number) {
                font = font_medium();
            }
            point_f_t text_point = heading_point(
                YAW_ROTATE_SP_RADIUS_LV - scale_h - YAW_ROTATE_SP_TEXT_GAP_LV -
                GES_SP_MIN_LV * 0.016667, delta);
            draw_label_center(layer, text, text_point, font, text_color);
        }
    }

    moveYawLvgl(layer, yaw, bgType, 2);
}

/* 航向三角形固定不动，顶部与左右刻度条的底部严格齐平。 */
static void drawYawTriangleColorLvgl(lv_layer_t * layer, lv_color_t color);

static void drawYawRotateVLineLvgl(lv_layer_t * layer)
{
    drawYawTriangleColorLvgl(layer, lv_color_hex(YAW_SP_SCALE_LINE_COLOR_LV));
}

static void drawYawTriangleColorLvgl(lv_layer_t * layer, lv_color_t color)
{
    float left = GES_SP_CENTER_X_LV - YAW_ROTATE_SP_TRIANGLE_W_LV * 0.5;
    float right = GES_SP_CENTER_X_LV + YAW_ROTATE_SP_TRIANGLE_W_LV * 0.5;
    draw_triangle(layer,
                  (point_f_t){left, YAW_ROTATE_SP_TRIANGLE_TOP_LV},
                  (point_f_t){right, YAW_ROTATE_SP_TRIANGLE_TOP_LV},
                  (point_f_t){GES_SP_CENTER_X_LV,
                              YAW_ROTATE_SP_TRIANGLE_TOP_LV + YAW_ROTATE_SP_TRIANGLE_H_LV},
                  color);
}

/* 左下角 / 右下角的标识（SPD / ALT），在单位文字下面一行（固定内容，进静态图层缓存）。 */
static void drawBottomTagsStaticLvgl(lv_layer_t * layer, lv_color_t color)
{
    draw_label_center(layer, GES_BOTTOM_LEFT_TAG_LV,
                      (point_f_t){GES_SP_W_LV * 0.072917, GES_BOTTOM_TAG_Y_LV},
                      font_medium(), color);
    draw_label_center(layer, GES_BOTTOM_RIGHT_TAG_LV,
                      (point_f_t){GES_SP_W_LV * 0.9375, GES_BOTTOM_TAG_Y_LV},
                      font_medium(), color);
}

/*
 * 静态图层缓存：横滚刻度（弧线/刻度线/数字）、LNAV/ANAV、SPD/ALT 这些位置和内容永远不变，
 * 但用 LVGL 每帧重画很贵（软件画弧要对整个外接矩形逐像素算遮罩，十几个文字每个都要逐字形混色），
 * 加上之后帧率从约 45 掉到约 35。
 * 这里在第一次进入姿态页时，把它们用白色画到一块临时黑底 canvas 上，只记下有内容的像素
 * （位置 + 抗锯齿透明度 + 颜色），之后每帧在背景画完后直接把这几千个像素混到 canvas 上。
 * 生成失败（内存不足等）时自动退回每帧用 LVGL 画。
 */
/* 缓存里的像素属于哪一组：每帧按当前状态决定画哪些组。 */
enum {
    STATIC_GROUP_ALWAYS = 0,   /* 一直显示 */
    STATIC_GROUP_GPS_NOFIX,    /* 没有 GPS 定位时的 BDST:/GPST:/LON:/LAT: 标题 */
    STATIC_GROUP_UNIT_KNOT,    /* 左下单位 kn */
    STATIC_GROUP_UNIT_KMH,     /* 左下单位 km/h */
    STATIC_GROUP_UNIT_METER,   /* 右下单位 m */
    STATIC_GROUP_UNIT_FEET,    /* 右下单位 ft */
    STATIC_GROUP_ZERO_TAPES,
};

typedef struct {
    uint32_t offset;  /* 在 canvas 缓冲里的像素下标：y * (stride / 2) + x */
    int16_t x;
    int16_t y;
    uint16_t color;   /* RGB565 */
    uint8_t alpha;
    uint8_t group;
} static_px_t;

typedef void (*static_draw_fn_t)(lv_layer_t * layer, lv_color_t color);

static static_px_t * gesStaticPixels;
static uint32_t gesStaticPixelCount;
static uint32_t gesStaticPixelCap;
static int8_t gesStaticState;   /* 0 = 未生成，1 = 可用，-1 = 生成失败 */

static bool static_px_push(const static_px_t * px)
{
    if(gesStaticPixelCount >= gesStaticPixelCap) {
        uint32_t new_cap = gesStaticPixelCap ? gesStaticPixelCap * 2 : 4096;
        static_px_t * grown = (static_px_t *)realloc(gesStaticPixels, new_cap * sizeof(static_px_t));
        if(grown == NULL) {
            return false;
        }
        gesStaticPixels = grown;
        gesStaticPixelCap = new_cap;
    }
    gesStaticPixels[gesStaticPixelCount++] = *px;
    return true;
}

static void drawUnitKnotStaticLvgl(lv_layer_t * layer, lv_color_t color)
{
    draw_label_center(layer, i18n_get(I18N_KNOT),
                      (point_f_t){GES_SP_W_LV * 0.072917, GES_UNIT_Y_LV}, font_medium(), color);
}

static void drawUnitKmhStaticLvgl(lv_layer_t * layer, lv_color_t color)
{
    draw_label_center(layer, i18n_get(I18N_KM_PER_HOUR),
                      (point_f_t){GES_SP_W_LV * 0.072917, GES_UNIT_Y_LV}, font_medium(), color);
}

static void drawUnitMeterStaticLvgl(lv_layer_t * layer, lv_color_t color)
{
    draw_label_center(layer, i18n_get(I18N_METER),
                      (point_f_t){GES_SP_W_LV * 0.9375, GES_UNIT_Y_LV}, font_medium(), color);
}

static void drawUnitFeetStaticLvgl(lv_layer_t * layer, lv_color_t color)
{
    draw_label_center(layer, i18n_get(I18N_FEET),
                      (point_f_t){GES_SP_W_LV * 0.9375, GES_UNIT_Y_LV}, font_medium(), color);
}

static void buildStaticOverlayLvgl(void)
{
    static const struct {
        static_draw_fn_t fn;
        uint32_t color;
        uint8_t group;
    } passes[] = {
#if ROLL_SCALE_SHOW_LV
        {drawRollScaleStaticLvgl, ROLL_SCALE_COLOR_LV, STATIC_GROUP_ALWAYS},
#endif
#if GPS_INFO_SHOW_LV
        {drawNavTagsStaticLvgl, GPS_INFO_COLOR_LV, STATIC_GROUP_ALWAYS},
        {drawGpsNoFixStaticLvgl, GPS_INFO_COLOR_LV, STATIC_GROUP_GPS_NOFIX},
#endif
        {drawBottomTagsStaticLvgl, TWO_SP_SCALE_TEXT_COLOR_LV, STATIC_GROUP_ALWAYS},
#if YAW_SP_COMPASS_SHOW_LV == 1
        {drawYawTriangleColorLvgl, YAW_SP_SCALE_LINE_COLOR_LV, STATIC_GROUP_ALWAYS},
#endif
        {drawUnitKnotStaticLvgl, TWO_SP_SCALE_TEXT_COLOR_LV, STATIC_GROUP_UNIT_KNOT},
        {drawUnitKmhStaticLvgl, TWO_SP_SCALE_TEXT_COLOR_LV, STATIC_GROUP_UNIT_KMH},
        {drawUnitMeterStaticLvgl, TWO_SP_SCALE_TEXT_COLOR_LV, STATIC_GROUP_UNIT_METER},
        {drawUnitFeetStaticLvgl, TWO_SP_SCALE_TEXT_COLOR_LV, STATIC_GROUP_UNIT_FEET},
        {drawZeroTapeTicks, TWO_SP_SCALE_LINE_COLOR_LV, STATIC_GROUP_ZERO_TAPES},
    };

    gesStaticState = -1;
    const uint32_t stride = lv_draw_buf_width_to_stride(GES_SP_W_LV, LV_COLOR_FORMAT_RGB565);
    const uint32_t stride_px = stride / sizeof(uint16_t);
    size_t size = stride * GES_SP_H_LV;
    void * buffer = heap_caps_aligned_calloc(LV_MAX(LV_DRAW_BUF_ALIGN, 64), 1, size,
                                             MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if(buffer == NULL) {
        ESP_LOGW(TAG, "Static overlay: no memory for temp canvas, draw every frame");
        return;
    }
    lv_obj_t * canvas = lv_canvas_create(gesScreenLvgl);
    lv_obj_add_flag(canvas, LV_OBJ_FLAG_HIDDEN);
    lv_canvas_set_buffer(canvas, buffer, GES_SP_W_LV, GES_SP_H_LV, LV_COLOR_FORMAT_RGB565);

    bool ok = true;
    gesStaticPixelCount = 0;
    for(size_t p = 0; p < sizeof(passes) / sizeof(passes[0]) && ok; p++) {
        lv_canvas_fill_bg(canvas, lv_color_black(), LV_OPA_COVER);
        lv_layer_t layer;
        lv_canvas_init_layer(canvas, &layer);
        passes[p].fn(&layer, lv_color_white());
        lv_canvas_finish_layer(canvas, &layer);

        const uint16_t color = lv_color_to_u16(lv_color_hex(passes[p].color));
        const uint16_t * pixels = (const uint16_t *)buffer;
        for(int32_t y = 0; y < GES_SP_H_LV && ok; y++) {
            const uint16_t * row = pixels + (uint32_t)y * stride_px;
            for(int32_t x = 0; x < GES_SP_W_LV; x++) {
                /* 白色画在黑底上：绿色通道（6 位）就是抗锯齿覆盖度。 */
                uint32_t g6 = (row[x] >> 5) & 0x3F;
                if(g6 < 2) {
                    continue;
                }
                static_px_t px = {
                    .offset = (uint32_t)y * stride_px + (uint32_t)x,
                    .x = (int16_t)x,
                    .y = (int16_t)y,
                    .color = color,
                    .alpha = (uint8_t)((g6 * 255U + 31U) / 63U),
                    .group = passes[p].group,
                };
                if(!static_px_push(&px)) {
                    ok = false;
                    break;
                }
            }
        }
    }

    lv_obj_delete(canvas);
    heap_caps_free(buffer);
    if(!ok) {
        free(gesStaticPixels);
        gesStaticPixels = NULL;
        gesStaticPixelCount = 0;
        gesStaticPixelCap = 0;
        ESP_LOGW(TAG, "Static overlay: pixel list alloc failed, draw every frame");
        return;
    }
    gesStaticState = 1;
    ESP_LOGI(TAG, "Static overlay cached: %lu pixels", (unsigned long)gesStaticPixelCount);
}

/* RGB565 快速混色（与 TFT_eSPI alphaBlend 相同的写法），alpha 0~255。 */
static inline uint16_t blend_rgb565_fast(uint16_t fg, uint16_t bg, uint32_t alpha)
{
    uint32_t rxb = bg & 0xF81F;
    rxb += ((fg & 0xF81F) - rxb) * (alpha >> 2) >> 6;
    uint32_t xgx = bg & 0x07E0;
    xgx += ((fg & 0x07E0) - xgx) * alpha >> 8;
    return (uint16_t)((rxb & 0xF81F) | (xgx & 0x07E0));
}

static bool static_overlay_ready(void)
{
    return gesStaticState == 1;
}

/*
 * 每帧：背景画完后直接把缓存的像素混进 canvas；之后的 LVGL 元素正常盖在上面。
 * group_mask 的第 n 位为 1 表示画第 n 组。
 */
static void drawStaticOverlayLvgl(lv_layer_t * layer, uint32_t group_mask)
{
    if(gesStaticState == 0) {
        buildStaticOverlayLvgl();
    }
    if(gesStaticState != 1) {
        /* 缓存不可用：一直显示的部分退回每帧用 LVGL 画（其余组由调用处自己画）。 */
#if ROLL_SCALE_SHOW_LV
        drawRollScaleStaticLvgl(layer, lv_color_hex(ROLL_SCALE_COLOR_LV));
#endif
#if GPS_INFO_SHOW_LV
        drawNavTagsStaticLvgl(layer, lv_color_hex(GPS_INFO_COLOR_LV));
#endif
        drawBottomTagsStaticLvgl(layer, lv_color_hex(TWO_SP_SCALE_TEXT_COLOR_LV));
        return;
    }
    if(layer->draw_buf == NULL || layer->draw_buf->data == NULL) {
        return;
    }
    uint16_t * base = (uint16_t *)layer->draw_buf->data;
    const lv_area_t clip = layer->_clip_area;
    const bool full_clip = clip.x1 <= 0 && clip.y1 <= 0 &&
                           clip.x2 >= GES_SP_W_LV - 1 && clip.y2 >= GES_SP_H_LV - 1;
    const static_px_t * p = gesStaticPixels;
    const static_px_t * end = gesStaticPixels + gesStaticPixelCount;
    for(; p < end; p++) {
        if(((group_mask >> p->group) & 1U) == 0) {
            continue;
        }
        if(!full_clip &&
           (p->x < clip.x1 || p->x > clip.x2 || p->y < clip.y1 || p->y > clip.y2)) {
            continue;
        }
        if(drawing_tiles && !(drawing_tiles->redraw[p->y/12] & (1u<<(p->x/16)))) continue;
        uint16_t * pixel = base + p->offset;
        *pixel = p->alpha >= 252 ? p->color : blend_rgb565_fast(p->color, *pixel, p->alpha);
    }
}

static bool createGesturePageLvgl(void)
{
    if(bgSprAllHoriLvgl != NULL) {
        return true;
    }

    /*
     * 整个姿态页只使用一个 RGB565 离屏 canvas。完成一帧绘制后由 LVGL
     * 统一推送到屏幕，作用与原 bgSprAllHori.pushSprite(x, y) 相同。
     */
    uint32_t stride = lv_draw_buf_width_to_stride(GES_SP_W_LV, LV_COLOR_FORMAT_RGB565);
    size_t buffer_size = stride * GES_SP_H_LV;
    /* 64 字节对齐 + DMA 能力：直接送屏时 PPA 要从这块缓冲读取。 */
    gesCanvasBufferCountLvgl = 0;
    for(uint32_t i = 0; i < GES_CANVAS_BUFFER_COUNT; i++) {
        gesCanvasBuffersLvgl[i] = heap_caps_aligned_calloc(
            LV_MAX(LV_DRAW_BUF_ALIGN, 64), 1, buffer_size,
            MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if(gesCanvasBuffersLvgl[i] == NULL) {
            break;
        }
        gesBufferBgTypeLvgl[i] = 0;
        gesCanvasBufferCountLvgl++;
    }
    if(gesCanvasBufferCountLvgl == 0) {
        ESP_LOGE(TAG, "Failed to allocate %u-byte attitude canvas", (unsigned)buffer_size);
        return false;
    }
    if(gesCanvasBufferCountLvgl < GES_CANVAS_BUFFER_COUNT) {
        ESP_LOGW(TAG, "Only %u attitude canvas buffer(s), draw/present will not overlap",
                 (unsigned)gesCanvasBufferCountLvgl);
    }
    gesDrawBufferIndexLvgl = 0;
    bgSprAllHoriBufferLvgl = gesCanvasBuffersLvgl[0];

    gesScreenLvgl = lv_obj_create(NULL);
    lv_obj_add_event_cb(gesScreenLvgl,dismiss_layout,LV_EVENT_SCREEN_UNLOADED,NULL);
    lv_obj_remove_flag(gesScreenLvgl, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(gesScreenLvgl, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(gesScreenLvgl, LV_OPA_COVER, 0);
    bgSprAllHoriLvgl = lv_canvas_create(gesScreenLvgl);
    lv_canvas_set_buffer(bgSprAllHoriLvgl, bgSprAllHoriBufferLvgl,
                         GES_SP_W_LV, GES_SP_H_LV, LV_COLOR_FORMAT_RGB565);
    lv_canvas_fill_bg(bgSprAllHoriLvgl, lv_color_hex(HORIZON_LVGL_SKY_COLOR), LV_OPA_COVER);
    lv_obj_remove_flag(bgSprAllHoriLvgl, LV_OBJ_FLAG_SCROLLABLE);
    if(gesDirectPresentLvgl) {
        lv_obj_add_flag(bgSprAllHoriLvgl, LV_OBJ_FLAG_HIDDEN);
    }
    return true;
}

/* 直接送屏时把帧率等提示文字画在 canvas 顶部，样式与 LVGL top layer 上的标签一致。 */
static void drawOverlayTextLvgl(lv_layer_t * layer)
{
    if(!gesDirectPresentLvgl || gesOverlayTextLvgl[0] == '\0') {
        return;
    }
    const lv_font_t *font=&lv_font_montserrat_18;
    point_f_t pos={GES_SP_W_LV/2, 48};
    draw_label_center(layer,gesOverlayTextLvgl,(point_f_t){pos.x+1,pos.y+1},font,lv_color_black());
    draw_label_center(layer,gesOverlayTextLvgl,pos,font,lv_color_hex(0x39FF65));
}

/*
 * 按原 drawGestureByData() 的图层顺序绘制完整姿态页面：
 * 1：黑色全屏背景；2：全屏动态天地背景；3：黑底加中间独立姿态区域。
 */
/*
 * 分段计时（定位帧率瓶颈用）：GES_SECTION_PROFILE_ENABLED 置 1 时，每段画完立即让 LVGL 把这段的
 * 绘制任务执行掉，再记录耗时，每 60 帧打印一次各段平均耗时（日志 tag: ges_lvgl, "draw prof"）。
 * 平时 LVGL 会把所有绘制任务攒到最后一起执行，打开后总耗时基本不变，只是能看清楚每段花了多少。
 * 定位完问题后改回 0。
 */
#ifndef GES_SECTION_PROFILE_ENABLED
#define GES_SECTION_PROFILE_ENABLED 0
#endif

#if GES_SECTION_PROFILE_ENABLED
enum {
    GES_PROF_BG = 0,      /* 天地背景 */
    GES_PROF_STATIC,      /* 静态图层缓存（横滚刻度/LNAV/ANAV/SPD/ALT） */
    GES_PROF_COMPASS,     /* 底部航向罗盘 */
    GES_PROF_TOP_YAW,     /* 顶部航向数值框 */
    GES_PROF_TAPES,       /* 左右空速/高度刻度条 */
    GES_PROF_LADDER,      /* 中间俯仰刻度 + 飞机基准线 */
    GES_PROF_ROLL_PTR,    /* 横滚指针 + 横滚角数值 */
    GES_PROF_GPS,         /* 顶部 GPS 文字 */
    GES_PROF_MISC,        /* 航向三角 + 单位文字 + 帧率文字 */
    GES_PROF_COUNT
};
static const char * const gesProfNames[GES_PROF_COUNT] = {
    "bg", "static", "compass", "topyaw", "tapes", "ladder", "rollptr", "gps", "misc",
};
static uint64_t gesProfTotalUs[GES_PROF_COUNT];
static uint32_t gesProfFrames;
static int64_t gesProfMarkUs;

/* 立即执行这一层里已经提交的绘制任务（与 lv_canvas_finish_layer 的循环相同）。 */
static void ges_prof_flush(lv_layer_t * layer)
{
    while(layer->draw_task_head) {
        lv_draw_dispatch_wait_for_request();
        if(!lv_draw_dispatch_layer(NULL, layer)) {
            lv_draw_wait_for_finish();
            lv_draw_dispatch_request();
        }
    }
}

static void ges_prof_begin(void)
{
    gesProfMarkUs = esp_timer_get_time();
}

static void ges_prof_mark(lv_layer_t * layer, int section)
{
    if(layer != NULL) {
        ges_prof_flush(layer);
    }
    int64_t now = esp_timer_get_time();
    gesProfTotalUs[section] += (uint64_t)(now - gesProfMarkUs);
    gesProfMarkUs = now;
}

static void ges_prof_end_frame(void)
{
    if(++gesProfFrames < 60) {
        return;
    }
    char line[200];
    int n = snprintf(line, sizeof(line), "draw prof (us/frame):");
    uint64_t sum = 0;
    for(int i = 0; i < GES_PROF_COUNT && n > 0 && (size_t)n < sizeof(line); i++) {
        uint32_t avg = (uint32_t)(gesProfTotalUs[i] / gesProfFrames);
        sum += avg;
        n += snprintf(line + n, sizeof(line) - (size_t)n, " %s=%lu", gesProfNames[i], (unsigned long)avg);
        gesProfTotalUs[i] = 0;
    }
    ESP_LOGI(TAG, "%s total=%lu", line, (unsigned long)sum);
    gesProfFrames = 0;
}
#define GES_PROF_BEGIN() ges_prof_begin()
#define GES_PROF_MARK(layer, section) ges_prof_mark((layer), (section))
#define GES_PROF_END_FRAME() ges_prof_end_frame()
#else
#define GES_PROF_BEGIN() do {} while(0)
#define GES_PROF_MARK(layer, section) do {} while(0)
#define GES_PROF_END_FRAME() do {} while(0)
#endif

/* Car inclinometer: pitch moves only the centre tape; roll moves only the liquid.
 * Both use the same calibrated floating-point angles as the flight attitude page.
 */
static void drawInclinometerTextLvgl(lv_layer_t * layer, const char * text,
                                     point_f_t center, const lv_font_t * font,
                                     lv_color_t color)
{
    /* Keep the fixed readouts legible when the moving liquid passes behind them. */
    const float outline = LV_MAX(1, GES_SP_W_LV / 240);
    draw_label_center(layer, text, (point_f_t){center.x - outline, center.y}, font, lv_color_black());
    draw_label_center(layer, text, (point_f_t){center.x + outline, center.y}, font, lv_color_black());
    draw_label_center(layer, text, (point_f_t){center.x, center.y - outline}, font, lv_color_black());
    draw_label_center(layer, text, (point_f_t){center.x, center.y + outline}, font, lv_color_black());
    draw_label_center(layer, text, center, font, color);
}

static int32_t inclinometerDigitWidth(const lv_font_t * font)
{
    int32_t width = 0;
    for(char digit = '0'; digit <= '9'; digit++) {
        const char text[] = {digit, '\0'};
        width = LV_MAX(width, measure_text(text, font).x);
    }
    return width;
}

static void drawInclinometerValueLvgl(lv_layer_t * layer, int value,
                                      point_f_t center, const lv_font_t * font,
                                      lv_color_t color)
{
    /* Draw each digit separately: proportional glyphs and kerning must never
     * move another digit. Reserve at least two places, including around zero.
     * Keep the sign slot even for positive values, so crossing zero is stable.
     * The hundreds digit can only be 1 in the supported +/-180 degree range.
     */
    const lv_font_t * unit_font = &app_font_28;
    const int32_t cell = inclinometerDigitWidth(font);
    const int32_t sign_cell = cell / 2;
    const int32_t unit_cell = measure_text("°", unit_font).x;
    char digits[16];
    snprintf(digits, sizeof(digits), "%d", abs(value));
    const int count = (int)strlen(digits);
    const int places = LV_MAX(2, count);
    const int32_t hundreds_cell = count > 2 ? measure_text("1", font).x : 0;
    const int32_t digits_width = 2 * cell + hundreds_cell;
    const float left = center.x - (sign_cell + digits_width + unit_cell) * 0.5f;
    if(value < 0) {
        /* A substantial minus bar stays clear at a glance, with a black outline
         * against the moving liquid. Positive values leave this slot empty.
         */
        const int32_t thickness = LV_MAX(3, cell / 10);
        const int32_t outline = LV_MAX(1, GES_SP_W_LV / 240);
        const point_f_t start = {left + 2, center.y};
        const point_f_t end = {left + sign_cell - 2, center.y};
        draw_line(layer, start, end, lv_color_black(), thickness + outline * 2);
        draw_line(layer, start, end, color, thickness);
    }
    for(int i = 0; i < count; i++) {
        const char text[] = {digits[i], '\0'};
        const float digit_x = count > 2 && i == 0 ? hundreds_cell * 0.5f :
            hundreds_cell + (places - count + i - (count > 2 ? 1 : 0) + 0.5f) * cell;
        drawInclinometerTextLvgl(layer, text,
            (point_f_t){left + sign_cell + digit_x, center.y},
            font, color);
    }
    drawInclinometerTextLvgl(layer, "°",
        (point_f_t){left + sign_cell + digits_width + unit_cell * 0.5f, center.y},
        unit_font, color);
}

static void drawInclinometerLvgl(lv_layer_t * layer, const ges_data_t * data)
{
    const float w = GES_SP_W_LV, h = GES_SP_H_LV;
    const float cx = w * 0.5f, cy = h * 0.5f;
    /* At 480x480 the complete bowl is 427px wide; enlarged scale labels sit
     * along the screen edges. Keep the pitch tape inside the circular outline.
     */
    const float radius = LV_MIN(w * 0.445f, h * 0.47f);
    const float tape_half = w * 0.085f;
    const float pitch = ges_pitch_deg(data), roll = ges_roll_deg(data);
    const float angle = roll * GES_DEG_TO_RAD;
    const float sn = sinf(angle), cs = cosf(angle);
    const lv_color_t cyan = lv_color_hex(0x24DDE3);
    const lv_color_t yellow = lv_color_hex(0xF5BF32);
    const lv_color_t pink = lv_color_hex(0xFF79BE);
    const lv_color_t white = lv_color_hex(0xD9E9F5);
    const lv_color_t muted = lv_color_hex(0x718697);
    const int32_t stroke = LV_MAX(1, (int32_t)(w / 240));

    // Rasterize the same half-plane in contiguous RGB565 rows. Hundreds
    // of vertical LVGL draw tasks caused cache misses and long touch stalls.
    const uint16_t liquid=lv_color_to_u16(cyan);
    const int limit=(int)radius;
    const int gap=(int)ceilf(tape_half+w*.025f);
    for(int dy=-limit;dy<=limit;dy++){
        int edge=(int)sqrtf(radius*radius-dy*dy);
        int left=-edge, right=edge;
        // Liquid is below the line: dy*cos(roll) >= dx*sin(roll).
        if(fabsf(sn)<.0001f){
            if(dy*cs<0) continue;
        }else if(sn>0){
            int boundary=(int)floorf(dy*cs/sn);
            right=LV_MIN(right,boundary);
        }else{
            int boundary=(int)ceilf(dy*cs/sn);
            left=LV_MAX(left,boundary);
        }
        if(left>right) continue;
        uint16_t *row=lv_draw_buf_goto_xy(layer->draw_buf,(int)cx,(int)cy+dy);
        for(int dx=left;dx<=LV_MIN(right,-gap);dx++) row[dx]=liquid;
        for(int dx=LV_MAX(left,gap);dx<=right;dx++) row[dx]=liquid;
    }

    lv_draw_arc_dsc_t arc;
    lv_draw_arc_dsc_init(&arc);
    arc.center = (lv_point_t){(int32_t)cx, (int32_t)cy};
    arc.radius = (uint16_t)(radius + stroke);
    arc.start_angle = 0;
    arc.end_angle = 360;
    arc.width = stroke;
    arc.color = cyan;
    arc.opa = LV_OPA_COVER;
    lv_draw_arc(layer, &arc);

    /* Roll graduations follow both sides of the bowl. */
    for(int side = -1; side <= 1; side += 2) {
        for(int mark = -40; mark <= 40; mark += 10) {
            float a = mark * GES_DEG_TO_RAD;
            float dx = cosf(a), dy = sinf(a);
            point_f_t p1 = {cx + side * (radius + w * 0.006f) * dx,
                            cy + (radius + w * 0.006f) * dy};
            point_f_t p2 = {cx + side * (radius + w * 0.016f) * dx,
                            cy + (radius + w * 0.016f) * dy};
            draw_line(layer, p1, p2, white, stroke);
            char text[8];
            snprintf(text, sizeof(text), "%d", abs(mark));
            const lv_font_t * scale_font = &app_font_28;
            lv_point_t text_size = measure_text(text, scale_font);
            float label_radius = radius + w * 0.06f;
            /* Clamp the larger labels to the screen instead of clipping digits. */
            float label_dx = LV_MIN(label_radius * dx, cx - text_size.x * 0.5f - stroke);
            draw_label_center(layer, text,
                (point_f_t){cx + side * label_dx, cy + label_radius * dy}, scale_font, white);
        }
    }

    lv_area_t tape = {(int32_t)(cx - tape_half), (int32_t)(cy - radius + stroke * 5),
                      (int32_t)(cx + tape_half), (int32_t)(cy + radius - stroke * 5)};
    draw_rect(layer, tape, lv_color_hex(0x0C1117), muted, stroke);
    lv_area_t saved_clip = layer->_clip_area;
    layer->_clip_area = intersect_area(saved_clip, tape);
    const lv_font_t * pitch_scale_font = &lv_font_montserrat_40;
    if(2 * inclinometerDigitWidth(pitch_scale_font) + stroke * 11 > tape.x2 - tape.x1) {
        pitch_scale_font = &app_font_28;
    }
    /* At level, 0 is at the centre and 20 is at the top/bottom of the tape.
     * Leave half a label of clearance so the endpoint digits remain complete.
     * 30 through 50 stay offscreen until the pitch tape scrolls towards them.
     */
    const float label_half_h = lv_font_get_line_height(pitch_scale_font) * 0.5f;
    const float scale_half_span = LV_MIN(cy - tape.y1, tape.y2 - cy) - label_half_h - stroke;
    const float px_per_degree = scale_half_span / 20.0f;
    const float zero_y = cy + pitch * px_per_degree;
    if(zero_y <= tape.y2 - stroke) {
        /* A narrow edge strip replaces the old solid half-width orange block. */
        draw_rect(layer, (lv_area_t){tape.x2 - stroke * 3,
                                    (int32_t)LV_MAX(tape.y1, zero_y),
                                    tape.x2 - stroke * 2, tape.y2 - stroke},
                  yellow, yellow, 0);
    }
    /* Zero moves down for positive pitch, as on the existing attitude ladder.
     * Only draw 10-degree graduations. Above zero: number left, tick right;
     * below zero: tick left, number right. Zero itself is a thick line, no digit.
     */
    for(int mark = -50; mark <= 50; mark += 10) {
        if(mark == 0) continue;
        float y = cy + (pitch - mark) * px_per_degree;
        if(y < tape.y1 || y > tape.y2) continue;
        const float side = mark > 0 ? 1.0f : -1.0f;
        const float tick_end = tape_half - stroke * 4;
        char text[8];
        snprintf(text, sizeof(text), "%d", abs(mark));
        const lv_font_t * scale_font = pitch_scale_font;
        lv_point_t text_size = measure_text(text, scale_font);
        /* Anchor the enlarged numbers inside the tape and shorten the opposing
         * tick to fit, rather than clipping digits or drawing over them.
         */
        const float tick_length = LV_MAX(stroke * 3,
            LV_MIN(tape_half * 0.58f, 2 * tape_half - text_size.x - stroke * 8));
        draw_line(layer, (point_f_t){cx + side * (tick_end - tick_length), y},
                  (point_f_t){cx + side * tick_end, y}, yellow, 1);
        float text_x = mark > 0 ? tape.x1 + stroke * 2 + text_size.x * 0.5f :
                                 tape.x2 - stroke * 2 - text_size.x * 0.5f;
        draw_rect(layer,
            (lv_area_t){(int32_t)(text_x - text_size.x * 0.5f - 2),
                        (int32_t)(y - text_size.y * 0.5f - 1),
                        (int32_t)(text_x + text_size.x * 0.5f + 2),
                        (int32_t)(y + text_size.y * 0.5f + 1)},
            lv_color_hex(0x0C1117), lv_color_hex(0x0C1117), 0);
        draw_label_center(layer, text, (point_f_t){text_x, y}, scale_font, white);
    }
    /* Moving horizontal-zero mark is drawn after the scrolling labels. */
    draw_line(layer, (point_f_t){tape.x1 + stroke * 2, zero_y},
              (point_f_t){tape.x2 - stroke * 2, zero_y}, yellow, stroke * 2);
    layer->_clip_area = saved_clip;
    /* Fixed pointers identify the angle at the centre of the moving tape. */
    draw_triangle(layer, (point_f_t){cx - tape_half - w * 0.025f, cy - h * 0.012f},
                  (point_f_t){cx - tape_half - w * 0.025f, cy + h * 0.012f},
                  (point_f_t){cx - tape_half, cy}, yellow);
    draw_triangle(layer, (point_f_t){cx + tape_half + w * 0.025f, cy - h * 0.012f},
                  (point_f_t){cx + tape_half + w * 0.025f, cy + h * 0.012f},
                  (point_f_t){cx + tape_half, cy}, yellow);

    /* Readouts sit in the two empty areas above the liquid, inside the bowl.
     * Use large integer digits with a prominent minus. Fit the full signed
     * three-digit range once, so the font never changes with the live values.
     */
    const float readout_offset = (radius + tape_half + w * 0.025f) * 0.5f - stroke * 2;
    const float readout_width = radius - tape_half - w * 0.025f;
    const float title_y = cy - radius * 0.50f;
    const float value_y = cy - radius * 0.20f;
    const int pitch_value = (int)lroundf(pitch);
    const int roll_value = (int)lroundf(roll);
    const lv_font_t * value_fonts[] = {&inclinometer_digits_72,
        &lv_font_montserrat_48, &lv_font_montserrat_40, &app_font_28};
    const lv_font_t * value_font = value_fonts[3];
    for(size_t i = 0; i < sizeof(value_fonts) / sizeof(value_fonts[0]); i++) {
        const int32_t cell = inclinometerDigitWidth(value_fonts[i]);
        const int32_t width = 2 * cell + measure_text("1", value_fonts[i]).x +
                              cell / 2 + measure_text("°", &app_font_28).x;
        if(width <= readout_width) {
            value_font = value_fonts[i];
            break;
        }
    }
    drawInclinometerTextLvgl(layer, i18n_get(I18N_ZERO_PITCH),
        (point_f_t){cx - readout_offset, title_y}, &app_font_28, yellow);
    drawInclinometerTextLvgl(layer, i18n_get(I18N_ZERO_ROLL),
        (point_f_t){cx + readout_offset, title_y}, &app_font_28, pink);
    drawInclinometerValueLvgl(layer, pitch_value,
        (point_f_t){cx - readout_offset, value_y}, value_font, yellow);
    drawInclinometerValueLvgl(layer, roll_value,
        (point_f_t){cx + readout_offset, value_y}, value_font, pink);

    /* Fixed reading datum is the final layer: scrolling digits cannot cover it. */
    draw_line(layer, (point_f_t){cx - tape_half - w * 0.025f, cy},
              (point_f_t){cx + tape_half + w * 0.025f, cy}, yellow, stroke * 3);
}

// Retain complete instruments in each canvas, including their antialiased
// edges. An overlay touching even one tile invalidates the whole instrument.
static bool restore_region(horizon_tiles_t *t,int first,int end,uint32_t mask,bool changed)
{
    for(int r=first;r<end && !changed;r++)
        changed=(t->fixed[r]&mask)!=mask;
    if(changed)
        for(int r=first;r<end;r++) t->fixed[r]&=~mask;
    return changed;
}

static void drawGesturePageLvgl(int16_t bgType, const ges_data_t * data)
{
    /* 静态图层缓存要用自己的临时 canvas 画，必须在主 canvas 开始画之前生成。 */
    if(bgType != GES_TYPE_INCLINOMETER && gesStaticState == 0) {
        buildStaticOverlayLvgl();
    }
    /*
     * 天地背景直接写 RGB565 canvas，避免把每条扫描线提交成 LVGL draw task。
     * 坡度仪每帧先清黑底；类型 2 仅切入页面时初始化圆外四角。
     */
    bool incremental=gesDirectPresentLvgl && !GES_SECTION_PROFILE_ENABLED &&
        (bgType==2 || (bgType==3 && static_overlay_ready() && YAW_SP_COMPASS_SHOW_LV==1 &&
                       GES_SP_W_LV==480 && GES_SP_H_LV==480));
    if(bgType != 2 && !incremental) {
        lv_canvas_fill_bg(bgSprAllHoriLvgl, lv_color_black(), LV_OPA_COVER);
    }
    else if(bgType==2 && gesBufferBgTypeLvgl[gesDrawBufferIndexLvgl] != 2) {
        lv_canvas_fill_bg(bgSprAllHoriLvgl, lv_color_hex(HORIZON_LVGL_SKY_COLOR), LV_OPA_COVER);
    }
    gesBufferBgTypeLvgl[gesDrawBufferIndexLvgl] = bgType;

    drawing_tiles=NULL;
    horizon_begin(NULL,0);
    if(!incremental)
        tiles[gesDrawBufferIndexLvgl].groups=0;
    GES_PROF_BEGIN();
    lv_layer_t layer;
    lv_canvas_init_layer(bgSprAllHoriLvgl, &layer);
    lv_draw_task_t *last_cached=NULL;

    if(bgType == GES_TYPE_INCLINOMETER) {
        drawInclinometerLvgl(&layer, data);
    }
    else {

        /*
         * 固定不变的元素：横滚刻度、LNAV/ANAV、SPD/ALT、航向三角、单位文字、无定位时的 GPS 标题。
         * 背景画完后直接从缓存混进 canvas，按当前单位设置和定位状态选择要画的组。
         */
        const bool use_knot = gesture_use_knot();
        const bool use_feet = gesture_use_feet();
        const bool gps_fix = data->gps_fix_valid != 0;
        uint32_t static_groups = (1U << STATIC_GROUP_ALWAYS) |
            (1U << (use_knot ? STATIC_GROUP_UNIT_KNOT : STATIC_GROUP_UNIT_KMH)) |
            (1U << (use_feet ? STATIC_GROUP_UNIT_FEET : STATIC_GROUP_UNIT_METER));
        if(!gps_fix) {
            static_groups |= 1U << STATIC_GROUP_GPS_NOFIX;
        }
        int32_t air_speed_value = use_knot ? data->air_speed_kont : data->air_speed;
        int32_t altitude_value = use_feet ? data->altitude_feet : data->altitude;
        bool zero_tapes = bgType == 2 && air_speed_value == 0 && altitude_value == 0 &&
                          TWO_SP_SCALE_LINE_COLOR_LV == TWO_SP_SCALE_TEXT_COLOR_LV;
        if(zero_tapes) static_groups |= 1U << STATIC_GROUP_ZERO_TAPES;
        bool paint_tapes=true,paint_dial=true;
        if(incremental){
            drawing_tiles=&tiles[gesDrawBufferIndexLvgl];
            if(bgType==3) {
                static_groups|=HORIZON_WINDOW;
                horizon_tiles_t *t=drawing_tiles;
                bool reset=t->groups!=static_groups;
                uint8_t valid=(data->gps_speed_valid?1:0)|(data->gps_altitude_valid?2:0);
                int yaw=normalize_yaw(data->yaw);
                paint_tapes=restore_region(t,HORIZON_SIDE_FIRST,HORIZON_SIDE_END,HORIZON_SIDES,
                    reset || t->speed!=air_speed_value || t->altitude!=altitude_value || t->valid!=valid);
                paint_dial=restore_region(t,HORIZON_DIAL_FIRST,40,HORIZON_ALL,reset || t->yaw!=yaw);
                t->speed=air_speed_value;
                t->altitude=altitude_value;
                t->valid=valid;
                t->yaw=yaw;
            }
            horizon_begin(drawing_tiles,static_groups);
        }
        if(bgType == 2) {
            drawSkyGroudAngleByCircleLvgl(
                &layer, ges_pitch_deg(data), ges_roll_deg(data), ALL_HORI_SP_RADIUS_LV,
                GES_SP_CENTER_X_LV, GES_SP_CENTER_Y_LV);
        }
        else if(bgType == 3) {
            lv_area_t saved_clip = layer._clip_area;
            lv_area_t ellipse_clip = {
                ELLIPSE_SP_X_LV, ELLIPSE_SP_Y_LV,
                ELLIPSE_SP_X_LV + ELLIPSE_SP_W_LV - 1,
                ELLIPSE_SP_Y_LV + ELLIPSE_SP_H_LV(0) - 1,
            };
            layer._clip_area = intersect_area(saved_clip, ellipse_clip);
            drawSkyGroudAngleByCircleLvgl(
                &layer, ges_pitch_deg(data), ges_roll_deg(data), ELLIPSE_SP_RADIUS_LV,
                GES_SP_CENTER_X_LV, GES_SP_CENTER_Y_LV);
            layer._clip_area = saved_clip;
        }

        GES_PROF_MARK(&layer, GES_PROF_BG);

        horizon_begin(NULL,0);
        drawStaticOverlayLvgl(&layer, static_groups);
        drawing_tiles=NULL;
        bool cached_zero_tapes = zero_tapes && static_overlay_ready();
        GES_PROF_MARK(&layer, GES_PROF_STATIC);

        if(YAW_SP_COMPASS_SHOW_LV == 1 && paint_dial) {
            drawYawRotateSpLvgl(&layer, normalize_yaw(data->yaw), bgType);
        }
        GES_PROF_MARK(&layer, GES_PROF_COMPASS);

        /* 顶部航向值始终固定；黑底模式使用黑色框底，其余模式使用深灰框底。 */
        if(bgType!=3 || !incremental) moveYawLvgl(&layer, normalize_yaw(data->yaw), bgType, 1);
        GES_PROF_MARK(&layer, GES_PROF_TOP_YAW);

        /* 类型 3 的左右刻度条拥有独立深灰背景，与原 bgSprAirSpeed/bgSprAltitude 一致。 */
        if(bgType == 3 && paint_tapes) {
            lv_area_t left_bg = {
                0, TWO_SP_COMPONENT_TOP_LV,
                TWO_SP_WIDTH_LV - 1, TWO_SP_COMPONENT_TOP_LV + TWO_SP_HEIGHT_LV - 1,
            };
            lv_area_t right_bg = {
                GES_SP_W_LV - TWO_SP_WIDTH_LV, TWO_SP_COMPONENT_TOP_LV,
                GES_SP_W_LV - 1, TWO_SP_COMPONENT_TOP_LV + TWO_SP_HEIGHT_LV - 1,
            };
            draw_rect(&layer, left_bg, lv_color_hex(TWO_SP_SCALE_LINE_BG_COLOR_LV),
                      lv_color_black(), 0);
            draw_rect(&layer, right_bg, lv_color_hex(TWO_SP_SCALE_LINE_BG_COLOR_LV),
                      lv_color_black(), 0);
        }

        if(paint_tapes) {
            moveAirSpeedGraphLvgl(&layer, LEFT_FLOAT_SP_SHOW_LV == 1 ? air_speed_value : 0, bgType, cached_zero_tapes, data->gps_speed_valid);
            moveAltitudeGraphLvgl(&layer, RIGHT_FLOAT_SP_SHOW_LV == 1 ? altitude_value : 0, bgType, cached_zero_tapes, data->gps_altitude_valid);
        }
        if(bgType==3 && incremental) {
            // Everything queued so far belongs to the retained side panels
            // or compass. The top heading and subsequent overlays stay live.
            last_cached=layer.draw_task_head;
            while(last_cached && last_cached->next) last_cached=last_cached->next;
            moveYawLvgl(&layer, normalize_yaw(data->yaw), bgType, 1);
        }
        GES_PROF_MARK(&layer, GES_PROF_TAPES);

        /* 中间动态刻度的可视区域同时受左右控件、皇冠区域和底部罗盘限制。 */
        lv_area_t saved_clip = layer._clip_area;
        lv_area_t attitude_clip = {
            TWO_SP_WIDTH_LV,
            HORI_SP_VIEW_TOP_LV,
            GES_SP_W_LV - TWO_SP_WIDTH_LV - 1,
            YAW_ROTATE_SP_TRIANGLE_TOP_LV - 1,
        };
        if(bgType == 3) {
            lv_area_t ellipse_clip = {
                ELLIPSE_SP_X_LV, ELLIPSE_SP_Y_LV,
                ELLIPSE_SP_X_LV + ELLIPSE_SP_W_LV - 1,
                ELLIPSE_SP_Y_LV + ELLIPSE_SP_H_LV(0) - 1,
            };
            attitude_clip = intersect_area(attitude_clip, ellipse_clip);
        }
        layer._clip_area = intersect_area(saved_clip, attitude_clip);
        moveHoriSpLvgl(&layer, data);
        drawMidHoriLineLvgl(&layer);
        layer._clip_area = saved_clip;
        GES_PROF_MARK(&layer, GES_PROF_LADDER);

#if ROLL_SCALE_SHOW_LV
        drawRollPointerLvgl(&layer, ges_roll_deg(data));
#endif
        GES_PROF_MARK(&layer, GES_PROF_ROLL_PTR);
#if GPS_INFO_SHOW_LV
        /* 无定位时标题已在静态缓存里；有定位（或缓存不可用）时才每帧画。 */
        if(gps_fix || !static_overlay_ready()) {
            drawGpsInfoText(&layer, data, gps_fix, lv_color_hex(GPS_INFO_COLOR_LV));
        }
#endif
        GES_PROF_MARK(&layer, GES_PROF_GPS);

        /* 航向三角和单位文字已在静态缓存里；缓存不可用时才每帧画。 */
        if(!static_overlay_ready()) {
            if(YAW_SP_COMPASS_SHOW_LV == 1) {
                drawYawRotateVLineLvgl(&layer);
            }
            draw_label_center(&layer, i18n_get(use_knot ? I18N_KNOT : I18N_KM_PER_HOUR),
                              (point_f_t){GES_SP_W_LV * 0.072917, GES_UNIT_Y_LV},
                              font_medium(), lv_color_hex(TWO_SP_SCALE_TEXT_COLOR_LV));
            draw_label_center(&layer, i18n_get(use_feet ? I18N_FEET : I18N_METER),
                              (point_f_t){GES_SP_W_LV * 0.9375, GES_UNIT_Y_LV},
                              font_medium(), lv_color_hex(TWO_SP_SCALE_TEXT_COLOR_LV));
        }

    } /* flight attitude page */

    // The attitude canvas can bypass the LVGL screen compositor. Paint the
    // chooser into the frame itself so both direct and normal output show it.
    if(layout_preview && bgType!=GES_TYPE_INCLINOMETER){
        int cx=GES_SP_W_LV/2, cy=GES_SP_H_LV/2;
        draw_rect(&layer,(lv_area_t){cx-152,cy-45,cx+152,cy+45},
                  lv_color_hex(0x151d29),lv_color_hex(0x516075),2);
        for(int side=-1;side<=1;side+=2){
            int x=cx+side*114;
            draw_rect(&layer,(lv_area_t){x-28,cy-28,x+28,cy+28},
                      lv_color_hex(0x303e51),lv_color_black(),0);
            draw_label_center(&layer,side<0?LV_SYMBOL_UP:LV_SYMBOL_DOWN,
                              (point_f_t){x,cy},&lv_font_montserrat_28,lv_color_white());
        }
        const bool english=i18n_get_language()==I18N_LANGUAGE_EN;
        const char *name=bgType==2 ? (english?"Attitude 2":"姿态 2") : (english?"Attitude 3":"姿态 3");
        draw_label_center(&layer,name,(point_f_t){cx,cy},&app_font_28,lv_color_white());
    }
    drawOverlayTextLvgl(&layer);
    if(data->attitude_status != 0) {
        const char *status=data->attitude_status==1 ? "KEEP STILL" : "IMU OFFLINE";
        int cy=GES_SP_H_LV*65/100;
        draw_label_center(&layer,status,(point_f_t){GES_SP_W_LV/2+1,cy+1},font_small(),lv_color_black());
        draw_label_center(&layer,status,(point_f_t){GES_SP_W_LV/2,cy},font_small(),lv_color_hex(0xFACC15));
    }
    if(BATTERY_ENABLED && gesDirectPresentLvgl) {
        const int32_t battery_x = battery_ui_get_x(GES_SP_W_LV, GES_SP_H_LV);
        const int32_t battery_y = (int32_t)(GES_SP_H_LV * BATTERY_UI_CENTER_Y_RATIO) -
            BATTERY_UI_HEIGHT / 2;
        battery_ui_draw(&layer, &frameBatteryStatus, battery_x, battery_y);
    }

    if(tiles[gesDrawBufferIndexLvgl].groups)
        mark_overlay(&tiles[gesDrawBufferIndexLvgl],last_cached ? last_cached->next : layer.draw_task_head);
    lv_canvas_finish_layer(bgSprAllHoriLvgl, &layer);
    GES_PROF_MARK(NULL, GES_PROF_MISC);
    GES_PROF_END_FRAME();
    gesFrameDirtyLvgl = true;
}

static bool drawGestureByDataLvglInternal(int16_t bgType, ges_data_t ges_data,
                                         lv_obj_t * parent, int32_t x, int32_t y)
{
    if(!ges_lvgl_is_attitude_type(bgType) || !createGesturePageLvgl()) {
        return false;
    }
    if(ges_x != x || ges_y != y) {
        ges_x = x;
        ges_y = y;
        lv_obj_set_pos(bgSprAllHoriLvgl, x, y);
    }
    uint8_t speed_unit = config_save_get(CONFIG_SAVE_SPEED_UNIT);
    uint8_t altitude_unit = config_save_get(CONFIG_SAVE_ALTITUDE_UNIT);
    static bool last_battery_visible;
    bool battery_visible = BATTERY_ENABLED &&
        config_save_get(CONFIG_SAVE_BATTERY_DISPLAY) == BATTERY_DISPLAY_ON;
    frameBatteryStatus = battery_get_status();
    uint32_t battery_animation = battery_ui_animation_frame();
    // Debugger-only stress budget. Zero on boot. Redraw real samples even
    // when stationary, without changing the IMU, alarms or recorded data.
    static volatile uint32_t stress_frames;
    bool force_frame = bgType == 2 && stress_frames != 0;
    if(force_frame) --stress_frames;
    if(force_frame || !hasLastGesDataLvgl || lastBgTypeLvgl != bgType ||
       last_battery_visible != battery_visible ||
       (BATTERY_ENABLED && lastBatteryRevision != frameBatteryStatus.revision) ||
       (BATTERY_ENABLED && lastBatteryAnimationFrame != battery_animation) ||
       lastSpeedUnitLvgl != speed_unit ||
       lastAltitudeUnitLvgl != altitude_unit ||
       ges_data_changed(&lastGesDataLvgl, &ges_data) ||
       gesOverlayDirtyLvgl) {
        gesOverlayDirtyLvgl = false;
        drawGesturePageLvgl(bgType, &ges_data);
        lastGesDataLvgl = ges_data;
        last_battery_visible = battery_visible;
        hasLastGesDataLvgl = true;
        lastBgTypeLvgl = bgType;
        lastSpeedUnitLvgl = speed_unit;
        lastAltitudeUnitLvgl = altitude_unit;
        lastBatteryRevision = frameBatteryStatus.revision;
        lastBatteryAnimationFrame = battery_animation;
    }
    if(parent != NULL) {
        if(lv_obj_get_parent(bgSprAllHoriLvgl) != parent) {
            lv_obj_set_parent(bgSprAllHoriLvgl, parent);
        }
        lv_obj_set_pos(bgSprAllHoriLvgl, x, y);
        lv_obj_clear_flag(bgSprAllHoriLvgl, LV_OBJ_FLAG_HIDDEN);
        lv_obj_move_foreground(bgSprAllHoriLvgl);
    }
    else if(lv_screen_active() != gesScreenLvgl) {
        lv_screen_load(gesScreenLvgl);
    }
    return true;
}

bool drawGestureByDataLvgl(int16_t bgType, ges_data_t ges_data, int32_t x, int32_t y)
{
    return drawGestureByDataLvglInternal(bgType, ges_data, NULL, x, y);
}

bool drawGestureByDataLvglEmbedded(int16_t bgType, ges_data_t ges_data,
                                  lv_obj_t * parent, int32_t x, int32_t y)
{
    if(parent == NULL) {
        return false;
    }
    return drawGestureByDataLvglInternal(bgType, ges_data, parent, x, y);
}

lv_obj_t * ges_lvgl_get_canvas(void)
{
    return createGesturePageLvgl() ? bgSprAllHoriLvgl : NULL;
}

void ges_lvgl_set_direct_present(bool enable)
{
    if(gesDirectPresentLvgl == enable) {
        return;
    }
    gesDirectPresentLvgl = enable;
    /* 切换模式后强制重画一帧，保证马上有完整画面可提交。 */
    hasLastGesDataLvgl = false;
    if(bgSprAllHoriLvgl != NULL) {
        if(enable) {
            lv_obj_add_flag(bgSprAllHoriLvgl, LV_OBJ_FLAG_HIDDEN);
        }
        else {
            lv_obj_clear_flag(bgSprAllHoriLvgl, LV_OBJ_FLAG_HIDDEN);
            lv_obj_invalidate(bgSprAllHoriLvgl);
        }
    }
}

void ges_lvgl_set_overlay_text(const char * text)
{
    if(text == NULL) {
        text = "";
    }
    if(strncmp(gesOverlayTextLvgl, text, sizeof(gesOverlayTextLvgl)) == 0) {
        return;
    }
    snprintf(gesOverlayTextLvgl, sizeof(gesOverlayTextLvgl), "%s", text);
    if(gesDirectPresentLvgl) {
        gesOverlayDirtyLvgl = true;
    }
}

bool ges_lvgl_take_dirty_frame(const uint16_t ** buffer, uint32_t * width,
                               uint32_t * height, uint32_t * stride_bytes)
{
    if(!gesFrameDirtyLvgl || bgSprAllHoriLvgl == NULL) {
        return false;
    }
    gesFrameDirtyLvgl = false;
    lv_draw_buf_t * draw_buf = lv_canvas_get_draw_buf(bgSprAllHoriLvgl);
    if(draw_buf == NULL) {
        return false;
    }
    *buffer = (const uint16_t *)draw_buf->data;
    *width = draw_buf->header.w;
    *height = draw_buf->header.h;
    *stride_bytes = draw_buf->header.stride;

    /* 这一块交给送屏任务，下一帧画到另一块上（canvas 此时是隐藏的，切换缓冲不影响显示）。 */
    if(gesDirectPresentLvgl && gesCanvasBufferCountLvgl > 1) {
        gesDrawBufferIndexLvgl = (uint8_t)((gesDrawBufferIndexLvgl + 1) % gesCanvasBufferCountLvgl);
        bgSprAllHoriBufferLvgl = gesCanvasBuffersLvgl[gesDrawBufferIndexLvgl];
        lv_canvas_set_buffer(bgSprAllHoriLvgl, bgSprAllHoriBufferLvgl,
                             GES_SP_W_LV, GES_SP_H_LV, LV_COLOR_FORMAT_RGB565);
    }
    return true;
}

bool ges_has_two_buffers(void) { return gesCanvasBufferCountLvgl > 1; }
