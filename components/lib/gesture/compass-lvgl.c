#include "compass-lvgl.h"

#include "compass-ui-config.h"
#include "../i18n/i18n.h"
#include "../font/app-font.h"

#include "esp_heap_caps.h"
#include "esp_log.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define COMPASS_SIZE ((COMPS_SP_W) < (COMPS_SP_H) ? (COMPS_SP_W) : (COMPS_SP_H))
#define COMPASS_CENTER (COMPASS_SIZE / 2)
#define COMPASS_RADIUS (COMPASS_SIZE / 2)
#define COMPASS_DEG_TO_RAD 0.01745329251994329577f

#define COMPASS_BG_COLOR 0x000000
#define COMPASS_SCALE_COLOR 0xFFFFFF
#define COMPASS_CARDINAL_COLOR 0xFFFF00
#define COMPASS_MOVING_POINTER_COLOR 0xFFFF00
#define COMPASS_FIXED_POINTER_COLOR 0x00FFFF
#define COMPASS_YAW_DIGIT_COUNT 3
#define COMPASS_YAW_DIGIT_SCALE 384

static const char * TAG = "compass_lvgl";

static lv_obj_t * compass_screen;
static lv_obj_t * compass_canvas;
static lv_obj_t * compass_yaw_digits[COMPASS_YAW_DIGIT_COUNT];
static void * compass_canvas_buffer;
static int32_t compass_x;
static int32_t compass_y;
static int16_t last_yaw = -1;
static bool gps_source, gps_fix_valid, gps_heading_valid;
static bool heading_status_dirty = true;

void compass_lvgl_set_heading_status(bool gps, bool fix, bool heading)
{
    if(gps_source != gps || gps_fix_valid != fix || gps_heading_valid != heading)
        heading_status_dirty = true;
    gps_source = gps;
    gps_fix_valid = fix;
    gps_heading_valid = heading;
}
static int32_t last_yaw_digit_count;

static int32_t scale_px(int32_t value)
{
    return LV_MAX(1, (COMPASS_SIZE * value + 240) / 480);
}

static int16_t normalize_yaw(int16_t yaw)
{
    int32_t normalized = yaw % 360;
    if(normalized < 0) {
        normalized += 360;
    }
    return (int16_t)normalized;
}

static lv_point_precise_t point_at(float radius, float angle_deg)
{
    float angle = angle_deg * COMPASS_DEG_TO_RAD;
    lv_point_precise_t point = {
        .x = COMPASS_CENTER + radius * sinf(angle),
        .y = COMPASS_CENTER - radius * cosf(angle),
    };
    return point;
}

static lv_point_precise_t rotate_point(float x, float y, float angle_deg)
{
    float angle = angle_deg * COMPASS_DEG_TO_RAD;
    float dx = x - COMPASS_CENTER;
    float dy = y - COMPASS_CENTER;
    lv_point_precise_t point = {
        .x = COMPASS_CENTER + dx * cosf(angle) - dy * sinf(angle),
        .y = COMPASS_CENTER + dx * sinf(angle) + dy * cosf(angle),
    };
    return point;
}

static void draw_circle(lv_layer_t * layer, int32_t radius, lv_color_t fill_color,
                        lv_color_t border_color, int32_t border_width)
{
    lv_draw_rect_dsc_t dsc;
    lv_draw_rect_dsc_init(&dsc);
    dsc.radius = LV_RADIUS_CIRCLE;
    dsc.bg_opa = LV_OPA_COVER;
    dsc.bg_color = fill_color;
    dsc.border_opa = border_width > 0 ? LV_OPA_COVER : LV_OPA_TRANSP;
    dsc.border_color = border_color;
    dsc.border_width = border_width;
    dsc.border_side = LV_BORDER_SIDE_FULL;

    lv_area_t area = {
        COMPASS_CENTER - radius,
        COMPASS_CENTER - radius,
        COMPASS_CENTER + radius - 1,
        COMPASS_CENTER + radius - 1,
    };
    lv_draw_rect(layer, &dsc, &area);
}

static void draw_line(lv_layer_t * layer, lv_point_precise_t p1, lv_point_precise_t p2,
                      lv_color_t color, int32_t width)
{
    lv_draw_line_dsc_t dsc;
    lv_draw_line_dsc_init(&dsc);
    dsc.p1 = p1;
    dsc.p2 = p2;
    dsc.color = color;
    dsc.width = width;
    dsc.opa = LV_OPA_COVER;
    dsc.round_start = 1;
    dsc.round_end = 1;
    lv_draw_line(layer, &dsc);
}

static void draw_triangle(lv_layer_t * layer, lv_point_precise_t p0, lv_point_precise_t p1,
                          lv_point_precise_t p2, lv_color_t color)
{
    lv_draw_triangle_dsc_t dsc;
    lv_draw_triangle_dsc_init(&dsc);
    dsc.p[0] = p0;
    dsc.p[1] = p1;
    dsc.p[2] = p2;
    dsc.color = color;
    dsc.opa = LV_OPA_COVER;
    lv_draw_triangle(layer, &dsc);
}

static void draw_pointer(lv_layer_t * layer, lv_color_t color, float rotation)
{
    float size = COMPASS_SIZE;
    draw_triangle(layer,
                  rotate_point(size * 0.50f, size * 0.14f, rotation),
                  rotate_point(size * 0.46f, size * 0.19f, rotation),
                  rotate_point(size * 0.54f, size * 0.19f, rotation), color);
    draw_triangle(layer,
                  rotate_point(size * 0.50f, size * 0.19f, rotation),
                  rotate_point(size * 0.46f, size * 0.24f, rotation),
                  rotate_point(size * 0.54f, size * 0.24f, rotation), color);
    draw_triangle(layer,
                  rotate_point(size * 0.50f, size * 0.70f, rotation),
                  rotate_point(size * 0.46f, size * 0.75f, rotation),
                  rotate_point(size * 0.54f, size * 0.75f, rotation), color);
    draw_line(layer,
              rotate_point(size * 0.50f, size * 0.14f, rotation),
              rotate_point(size * 0.50f, size * 0.85f, rotation),
              color, scale_px(3));
}

static lv_point_t measure_label(const char * text, const lv_font_t * font)
{
    lv_point_t size;
    lv_text_get_size(&size, text, font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    return size;
}

static void draw_centered_label(lv_layer_t * layer, const char * text, lv_point_precise_t center,
                                const lv_font_t * font, lv_color_t color)
{
    lv_point_t text_size = measure_label(text, font);

    lv_draw_label_dsc_t dsc;
    lv_draw_label_dsc_init(&dsc);
    dsc.text = text;
    dsc.font = font;
    dsc.color = color;
    dsc.opa = LV_OPA_COVER;
    dsc.align = LV_TEXT_ALIGN_CENTER;
    dsc.text_local = 1;

    lv_area_t area = {
        center.x - text_size.x / 2,
        center.y - text_size.y / 2,
        center.x + (text_size.x + 1) / 2,
        center.y + (text_size.y + 1) / 2,
    };
    lv_draw_label(layer, &dsc, &area);
}

static void update_yaw_digit_positions(void)
{
    int32_t spacing = scale_px(48);
    int32_t slot_width = scale_px(44);
    int32_t start_x = compass_x + COMPASS_CENTER -
                      ((last_yaw_digit_count - 1) * spacing) / 2;
    int32_t center_y = compass_y + COMPASS_CENTER;

    for(int32_t i = 0; i < COMPASS_YAW_DIGIT_COUNT; i++) {
        if(i < last_yaw_digit_count) {
            lv_obj_set_size(compass_yaw_digits[i], slot_width, LV_SIZE_CONTENT);
            lv_obj_align(compass_yaw_digits[i], LV_ALIGN_TOP_LEFT,
                         start_x + i * spacing - slot_width / 2,
                         center_y - lv_font_montserrat_48.line_height / 2);
        }
    }
}

static void update_yaw_digits(int16_t yaw)
{
    char text[4];
    snprintf(text, sizeof(text), "%d", yaw);
    int32_t digit_count = (int32_t)strlen(text);
    bool layout_changed = digit_count != last_yaw_digit_count;
    last_yaw_digit_count = digit_count;

    for(int32_t i = 0; i < COMPASS_YAW_DIGIT_COUNT; i++) {
        if(i < digit_count) {
            char digit[2] = {text[i], '\0'};
            lv_label_set_text(compass_yaw_digits[i], digit);
            lv_obj_remove_flag(compass_yaw_digits[i], LV_OBJ_FLAG_HIDDEN);
        }
        else {
            lv_obj_add_flag(compass_yaw_digits[i], LV_OBJ_FLAG_HIDDEN);
        }
    }

    if(layout_changed) {
        update_yaw_digit_positions();
    }
}

static bool create_compass(void)
{
    if(compass_canvas != NULL) {
        return true;
    }

    uint32_t stride = lv_draw_buf_width_to_stride(COMPASS_SIZE, LV_COLOR_FORMAT_RGB565);
    size_t buffer_size = stride * COMPASS_SIZE;
    compass_canvas_buffer = heap_caps_malloc(buffer_size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if(compass_canvas_buffer == NULL) {
        ESP_LOGE(TAG, "Failed to allocate %u-byte compass canvas", (unsigned)buffer_size);
        return false;
    }

    compass_screen = lv_obj_create(NULL);
    lv_obj_remove_flag(compass_screen, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(compass_screen, lv_color_hex(COMPASS_BG_COLOR), 0);
    lv_obj_set_style_bg_opa(compass_screen, LV_OPA_COVER, 0);

    compass_canvas = lv_canvas_create(compass_screen);
    lv_canvas_set_buffer(compass_canvas, compass_canvas_buffer, COMPASS_SIZE, COMPASS_SIZE,
                         LV_COLOR_FORMAT_RGB565);
    lv_obj_set_pos(compass_canvas, compass_x, compass_y);
    lv_obj_remove_flag(compass_canvas, LV_OBJ_FLAG_SCROLLABLE);

    for(int32_t i = 0; i < COMPASS_YAW_DIGIT_COUNT; i++) {
        compass_yaw_digits[i] = lv_label_create(compass_screen);
        lv_label_set_text(compass_yaw_digits[i], "0");
        lv_obj_set_style_text_font(compass_yaw_digits[i], &lv_font_montserrat_48, 0);
        lv_obj_set_style_text_color(compass_yaw_digits[i],
                                    lv_color_hex(COMPASS_FIXED_POINTER_COLOR), 0);
        lv_obj_set_style_text_align(compass_yaw_digits[i], LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_transform_scale(compass_yaw_digits[i], COMPASS_YAW_DIGIT_SCALE, 0);
        lv_obj_set_style_transform_pivot_x(compass_yaw_digits[i], LV_PCT(50), 0);
        lv_obj_set_style_transform_pivot_y(compass_yaw_digits[i], LV_PCT(50), 0);
        lv_obj_add_flag(compass_yaw_digits[i], LV_OBJ_FLAG_HIDDEN);
    }
    last_yaw_digit_count = 1;
    update_yaw_digit_positions();
    return true;
}

static void render_compass(int16_t yaw)
{
    lv_canvas_fill_bg(compass_canvas, lv_color_hex(COMPASS_BG_COLOR), LV_OPA_COVER);

    lv_layer_t layer;
    lv_canvas_init_layer(compass_canvas, &layer);

    if(gps_source && (!gps_fix_valid || !gps_heading_valid)) {
        draw_circle(&layer, COMPASS_RADIUS, lv_color_hex(COMPASS_BG_COLOR),
                    lv_color_hex(COMPASS_SCALE_COLOR), scale_px(1));
        draw_centered_label(&layer, i18n_get(!gps_fix_valid ? I18N_NO_GPS_SIGNAL : I18N_NO_GPS_HEADING),
                            (lv_point_precise_t){COMPASS_CENTER, COMPASS_CENTER},
                            &app_font_22, lv_color_hex(0xFF5555));
        lv_canvas_finish_layer(compass_canvas, &layer);
        return;
    }

    draw_circle(&layer, COMPASS_RADIUS, lv_color_hex(COMPASS_BG_COLOR),
                lv_color_hex(COMPASS_SCALE_COLOR), scale_px(1));

    for(int32_t heading = 0; heading < 360; heading += 6) {
        bool major = (heading % 30) == 0;
        float angle = heading - yaw;
        float tick_length = major ? COMPASS_RADIUS * 0.12f : COMPASS_RADIUS * 0.05f;
        draw_line(&layer,
                  point_at(COMPASS_RADIUS - scale_px(2), angle),
                  point_at(COMPASS_RADIUS - tick_length, angle),
                  lv_color_hex(COMPASS_SCALE_COLOR), major ? scale_px(2) : scale_px(1));
    }

    for(int32_t heading = 0; heading < 360; heading += 30) {
        char text[4];
        const char * cardinal = NULL;
        if(heading == 0) cardinal = "N";
        else if(heading == 90) cardinal = "E";
        else if(heading == 180) cardinal = "S";
        else if(heading == 270) cardinal = "W";

        if(cardinal == NULL) {
            snprintf(text, sizeof(text), "%ld", (long)heading);
        }

        const char * label_text = cardinal != NULL ? cardinal : text;
        const lv_font_t * label_font =
            cardinal != NULL ? &lv_font_montserrat_28 : &lv_font_montserrat_18;
        float angle = heading - yaw;
        float angle_rad = angle * COMPASS_DEG_TO_RAD;
        lv_point_t text_size = measure_label(label_text, label_font);
        float radial_half_extent =
            fabsf(sinf(angle_rad)) * text_size.x * 0.5f +
            fabsf(cosf(angle_rad)) * text_size.y * 0.5f;
        float major_tick_inner_radius = COMPASS_RADIUS - COMPASS_RADIUS * 0.12f;
        float label_gap = cardinal != NULL ? scale_px(2) : scale_px(3);
        float label_radius = major_tick_inner_radius - label_gap - radial_half_extent;
        lv_point_precise_t center = point_at(label_radius, angle);

        draw_centered_label(&layer, label_text, center, label_font,
                            lv_color_hex(cardinal != NULL ? COMPASS_CARDINAL_COLOR : COMPASS_SCALE_COLOR));
    }

    draw_pointer(&layer, lv_color_hex(COMPASS_MOVING_POINTER_COLOR), -yaw);
    draw_pointer(&layer, lv_color_hex(COMPASS_FIXED_POINTER_COLOR), 0);

    draw_circle(&layer, (int32_t)(COMPASS_RADIUS * 0.35f), lv_color_hex(COMPASS_BG_COLOR),
                lv_color_hex(COMPASS_SCALE_COLOR), scale_px(1));

    char yaw_text[4];
    snprintf(yaw_text, sizeof(yaw_text), "%d", yaw);
    draw_centered_label(&layer, yaw_text,
                        (lv_point_precise_t){COMPASS_CENTER, COMPASS_CENTER},
                        &lv_font_montserrat_48,
                        lv_color_hex(COMPASS_FIXED_POINTER_COLOR));
    draw_centered_label(&layer, gps_source ? i18n_get(I18N_HEADING_GPS) : "IMU",
                        (lv_point_precise_t){COMPASS_CENTER, COMPASS_CENTER + COMPASS_SIZE * 0.11f},
                        &app_font_22, lv_color_hex(COMPASS_SCALE_COLOR));

    lv_canvas_finish_layer(compass_canvas, &layer);
}

static bool compass_lvgl_draw_internal(int16_t yaw, lv_obj_t * parent,
                                       int32_t x, int32_t y)
{
    if(!create_compass()) {
        return false;
    }

    yaw = normalize_yaw(yaw);
    if(compass_x != x || compass_y != y) {
        compass_x = x;
        compass_y = y;
        lv_obj_set_pos(compass_canvas, x, y);
        update_yaw_digit_positions();
    }

    static uint8_t last_language = 255;
    uint8_t language = (uint8_t)i18n_get_language();
    if(last_yaw != yaw || heading_status_dirty || last_language != language) {
        render_compass(yaw);
        last_yaw = yaw;
        heading_status_dirty = false;
        last_language = language;
    }

    if(parent != NULL) {
        if(lv_obj_get_parent(compass_canvas) != parent) {
            lv_obj_set_parent(compass_canvas, parent);
        }
        lv_obj_set_pos(compass_canvas, x, y);
        lv_obj_clear_flag(compass_canvas, LV_OBJ_FLAG_HIDDEN);
        lv_obj_move_foreground(compass_canvas);
    }
    else if(lv_screen_active() != compass_screen) {
        lv_screen_load(compass_screen);
    }
    return true;
}

bool compass_lvgl_draw_at(int16_t yaw, int32_t x, int32_t y)
{
    return compass_lvgl_draw_internal(yaw, NULL, x, y);
}

bool compass_lvgl_draw_embedded_at(int16_t yaw, lv_obj_t * parent,
                                  int32_t x, int32_t y)
{
    if(parent == NULL) {
        return false;
    }
    return compass_lvgl_draw_internal(yaw, parent, x, y);
}

bool compass_lvgl_draw(int16_t yaw)
{
    return compass_lvgl_draw_at(yaw, compass_x, compass_y);
}

void compass_lvgl_release_canvas(void)
{
    if(!compass_canvas || lv_screen_active()==compass_screen ||
       lv_obj_get_parent(compass_canvas)!=compass_screen) return;
    lv_obj_delete(compass_screen);
    compass_screen=compass_canvas=NULL;
    memset(compass_yaw_digits,0,sizeof compass_yaw_digits);
    heap_caps_free(compass_canvas_buffer);
    compass_canvas_buffer=NULL;
    last_yaw=-1;
    heading_status_dirty=true;
}

lv_obj_t * compass_lvgl_get_canvas(void)
{
    return create_compass() ? compass_canvas : NULL;
}

lv_obj_t * compass_lvgl_get_screen(void)
{
    return create_compass() ? compass_screen : NULL;
}
