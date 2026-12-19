#include <string.h>
#include "speed-ui.h"
#include "speed-ui-config.h"
#include "../configui/config-save.h"

static lv_obj_t * speed_screen;
static lv_obj_t * speed_canvas;
static lv_obj_t * speed_scale;
static lv_obj_t * speed_progress;
static lv_obj_t * speed_digit_labels[SPEED_UI_DIGIT_COUNT];
static lv_obj_t * speed_glow;
static bool styles_initialized;
static int32_t speed_digit_count;
static int32_t last_speed_value = -2;
static uint32_t last_speed_color;
static int32_t last_speed_range_max;
static int32_t speed_canvas_x = SPEED_UI_CANVAS_DEFAULT_X;
static int32_t speed_canvas_y = SPEED_UI_CANVAS_DEFAULT_Y;

static lv_style_t scale_main_style;
static lv_style_t scale_minor_style;
static lv_style_t scale_major_style;
static lv_style_t scale_very_low_style;
static lv_style_t scale_low_style;
static lv_style_t scale_mid_style;
static lv_style_t scale_high_style;
static lv_scale_section_t * scale_very_low_section;
static lv_scale_section_t * scale_low_section;
static lv_scale_section_t * scale_mid_section;
static lv_scale_section_t * scale_high_section;

static int32_t speed_range_max_value(void)
{
    switch(config_save_get(CONFIG_SAVE_SPEED_RANGE)) {
        case SPEED_RANGE_480:
            return 480;
        case SPEED_RANGE_960:
            return 960;
        case SPEED_RANGE_240:
        default:
            return SPEED_UI_DEFAULT_MAX_VALUE;
    }
}

static int32_t round_speed(float speed)
{
    if(speed < SPEED_UI_MIN) {
        return SPEED_UI_MIN;
    }
    return (int32_t)(speed + 0.5f);
}

static lv_obj_t * create_ring(lv_obj_t * parent, int size, int border_width, uint32_t color, uint8_t opa)
{
    lv_obj_t * ring = lv_obj_create(parent);
    lv_obj_remove_style_all(ring);
    lv_obj_set_size(ring, size, size);
    lv_obj_center(ring);
    lv_obj_set_style_radius(ring, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(ring, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(ring, border_width, 0);
    lv_obj_set_style_border_color(ring, lv_color_hex(color), 0);
    lv_obj_set_style_border_opa(ring, opa, 0);
    lv_obj_remove_flag(ring, LV_OBJ_FLAG_SCROLLABLE);
    return ring;
}

static void init_styles(void)
{
    if(styles_initialized) {
        return;
    }

    lv_style_init(&scale_main_style);
    lv_style_set_arc_color(&scale_main_style, lv_color_hex(SPEED_UI_SCALE_MAIN_COLOR));
    lv_style_set_arc_width(&scale_main_style, SPEED_UI_SCALE_MAIN_WIDTH);

    lv_style_init(&scale_minor_style);
    lv_style_set_line_color(&scale_minor_style, lv_color_hex(SPEED_UI_SCALE_MINOR_COLOR));
    lv_style_set_line_width(&scale_minor_style, SPEED_UI_SCALE_MINOR_WIDTH);
    lv_style_set_length(&scale_minor_style, SPEED_UI_SCALE_MINOR_LENGTH);

    lv_style_init(&scale_major_style);
    lv_style_set_text_font(&scale_major_style, SPEED_UI_SCALE_TEXT_FONT);
    lv_style_set_text_color(&scale_major_style, lv_color_hex(SPEED_UI_SCALE_TEXT_COLOR));
    lv_style_set_line_color(&scale_major_style, lv_color_hex(SPEED_UI_SCALE_MAJOR_COLOR));
    lv_style_set_line_width(&scale_major_style, SPEED_UI_SCALE_MAJOR_WIDTH);
    lv_style_set_length(&scale_major_style, SPEED_UI_SCALE_MAJOR_LENGTH);

    lv_style_init(&scale_very_low_style);
    lv_style_set_line_color(&scale_very_low_style, lv_color_hex(SPEED_UI_VERY_LOW_COLOR));
    lv_style_set_line_width(&scale_very_low_style, SPEED_UI_SECTION_VERY_LOW_WIDTH);

    lv_style_init(&scale_low_style);
    lv_style_set_line_color(&scale_low_style, lv_color_hex(SPEED_UI_LOW_COLOR));
    lv_style_set_line_width(&scale_low_style, SPEED_UI_SECTION_LOW_WIDTH);

    lv_style_init(&scale_mid_style);
    lv_style_set_line_color(&scale_mid_style, lv_color_hex(SPEED_UI_MID_COLOR));
    lv_style_set_line_width(&scale_mid_style, SPEED_UI_SECTION_MID_WIDTH);

    lv_style_init(&scale_high_style);
    lv_style_set_line_color(&scale_high_style, lv_color_hex(SPEED_UI_HIGH_COLOR));
    lv_style_set_line_width(&scale_high_style, SPEED_UI_SECTION_HIGH_WIDTH);

    styles_initialized = true;
}

static lv_scale_section_t * add_scale_section(int min, int max, lv_style_t * style)
{
    lv_scale_section_t * section = lv_scale_add_section(speed_scale);
    lv_scale_set_section_range(speed_scale, section, min, max);
    lv_scale_set_section_style_items(speed_scale, section, style);
    lv_scale_set_section_style_indicator(speed_scale, section, style);
    return section;
}

static void apply_speed_range(int32_t max_value)
{
    int32_t quarter = max_value / 4;
    lv_scale_set_range(speed_scale, SPEED_UI_MIN, max_value);
    lv_arc_set_range(speed_progress, SPEED_UI_MIN, max_value);
    lv_scale_set_section_range(speed_scale, scale_very_low_section, SPEED_UI_MIN, quarter);
    lv_scale_set_section_range(speed_scale, scale_low_section, quarter, quarter * 2);
    lv_scale_set_section_range(speed_scale, scale_mid_section, quarter * 2, quarter * 3);
    lv_scale_set_section_range(speed_scale, scale_high_section, quarter * 3, max_value);
    last_speed_range_max = max_value;
    last_speed_value = -2;
    last_speed_color = 0;
    lv_obj_invalidate(speed_scale);
    lv_obj_invalidate(speed_progress);
}

static void update_speed_digits(int32_t value)
{
    char text[12];
    if(value<0) strcpy(text,"--");
    else lv_snprintf(text,sizeof(text),"%ld",(long)value);

    int32_t digit_count = value>=0 ? 1 : 2;
    if(value >= 1000) {
        digit_count = 4;
    }
    else if(value >= 100) {
        digit_count = 3;
    }
    else if(value >= 10) {
        digit_count = 2;
    }

    bool layout_changed = digit_count != speed_digit_count;
    int32_t start_x = -((digit_count - 1) * SPEED_UI_DIGIT_SPACING) / 2;
    for(int32_t i = 0; i < SPEED_UI_DIGIT_COUNT; i++) {
        if(i < digit_count) {
            char digit[2] = {text[i], '\0'};
            if(lv_label_get_text(speed_digit_labels[i])[0] != digit[0]) {
                lv_label_set_text(speed_digit_labels[i], digit);
            }
            if(layout_changed) {
                lv_obj_align(speed_digit_labels[i], LV_ALIGN_CENTER,
                             start_x + i * SPEED_UI_DIGIT_SPACING, 0);
                lv_obj_remove_flag(speed_digit_labels[i], LV_OBJ_FLAG_HIDDEN);
            }
        }
        else if(layout_changed) {
            lv_obj_add_flag(speed_digit_labels[i], LV_OBJ_FLAG_HIDDEN);
        }
    }
    speed_digit_count = digit_count;
}

static lv_obj_t * create_progress_arc(int32_t max_value)
{
    lv_obj_t * arc = lv_arc_create(speed_canvas);
    lv_obj_remove_style_all(arc);
    lv_obj_set_size(arc, SPEED_UI_PROGRESS_SIZE, SPEED_UI_PROGRESS_SIZE);
    lv_obj_center(arc);
    lv_arc_set_mode(arc, LV_ARC_MODE_NORMAL);
    lv_arc_set_range(arc, SPEED_UI_MIN, max_value);
    lv_arc_set_bg_angles(arc, 0, SPEED_UI_ARC_ANGLE);
    lv_arc_set_rotation(arc, SPEED_UI_ROTATION);
    lv_obj_set_style_arc_width(arc, SPEED_UI_PROGRESS_WIDTH, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(arc, lv_color_hex(SPEED_UI_VERY_LOW_COLOR), LV_PART_INDICATOR);
    lv_obj_set_style_arc_opa(arc, SPEED_UI_PROGRESS_OPA, LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(arc, false, LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(arc, LV_OPA_TRANSP, LV_PART_KNOB);
    lv_obj_remove_flag(arc, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(arc, LV_OBJ_FLAG_SCROLLABLE);
    lv_arc_set_value(arc, SPEED_UI_MIN);
    return arc;
}

static void speed_ui_create(void)
{
    init_styles();
    int32_t max_value = speed_range_max_value();

    speed_screen = lv_obj_create(NULL);
    lv_obj_remove_flag(speed_screen, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(speed_screen, lv_color_hex(SPEED_UI_BG_COLOR), 0);
    lv_obj_set_style_bg_opa(speed_screen, SPEED_UI_BG_OPA, 0);

    speed_canvas = lv_obj_create(speed_screen);
    lv_obj_remove_style_all(speed_canvas);
    lv_obj_set_size(speed_canvas, SPEED_UI_CANVAS_SIZE, SPEED_UI_CANVAS_SIZE);
    lv_obj_set_pos(speed_canvas, speed_canvas_x, speed_canvas_y);
    lv_obj_set_style_bg_color(speed_canvas, lv_color_hex(SPEED_UI_CANVAS_BG_COLOR), 0);
    lv_obj_set_style_bg_opa(speed_canvas, SPEED_UI_CANVAS_BG_OPA, 0);
    lv_obj_remove_flag(speed_canvas, LV_OBJ_FLAG_SCROLLABLE);

    create_ring(speed_canvas, SPEED_UI_OUTER_RING_SIZE, SPEED_UI_OUTER_RING_WIDTH,
                SPEED_UI_OUTER_RING_COLOR, SPEED_UI_OUTER_RING_OPA);

    speed_progress = create_progress_arc(max_value);

    speed_scale = lv_scale_create(speed_canvas);
    lv_obj_set_size(speed_scale, SPEED_UI_SCALE_SIZE, SPEED_UI_SCALE_SIZE);
    lv_obj_center(speed_scale);
    lv_scale_set_mode(speed_scale, LV_SCALE_MODE_ROUND_INNER);
    lv_scale_set_range(speed_scale, SPEED_UI_MIN, max_value);
    lv_scale_set_total_tick_count(speed_scale, SPEED_UI_SCALE_TICK_COUNT);
    lv_scale_set_major_tick_every(speed_scale, SPEED_UI_SCALE_MAJOR_EVERY);
    lv_scale_set_angle_range(speed_scale, SPEED_UI_ARC_ANGLE);
    lv_scale_set_rotation(speed_scale, SPEED_UI_ROTATION);
    lv_scale_set_label_show(speed_scale, true);
    lv_obj_set_style_bg_opa(speed_scale, LV_OPA_TRANSP, 0);
    lv_obj_add_style(speed_scale, &scale_main_style, LV_PART_MAIN);
    lv_obj_add_style(speed_scale, &scale_minor_style, LV_PART_ITEMS);
    lv_obj_add_style(speed_scale, &scale_major_style, LV_PART_INDICATOR);

    int32_t quarter = max_value / 4;
    scale_very_low_section = add_scale_section(SPEED_UI_MIN, quarter, &scale_very_low_style);
    scale_low_section = add_scale_section(quarter, quarter * 2, &scale_low_style);
    scale_mid_section = add_scale_section(quarter * 2, quarter * 3, &scale_mid_style);
    scale_high_section = add_scale_section(quarter * 3, max_value, &scale_high_style);
    last_speed_range_max = max_value;

    speed_glow = lv_obj_create(speed_canvas);
    lv_obj_remove_style_all(speed_glow);
    lv_obj_set_size(speed_glow, SPEED_UI_CENTER_SIZE, SPEED_UI_CENTER_SIZE);
    lv_obj_center(speed_glow);
    lv_obj_set_style_radius(speed_glow, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(speed_glow, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(speed_glow, 0, 0);
    lv_obj_remove_flag(speed_glow, LV_OBJ_FLAG_SCROLLABLE);

    for(int32_t i = 0; i < SPEED_UI_DIGIT_COUNT; i++) {
        speed_digit_labels[i] = lv_label_create(speed_glow);
        lv_label_set_text(speed_digit_labels[i], "0");
        lv_obj_set_size(speed_digit_labels[i], SPEED_UI_DIGIT_SLOT_WIDTH, LV_SIZE_CONTENT);
        lv_obj_set_style_text_font(speed_digit_labels[i], SPEED_UI_DIGIT_FONT, 0);
        lv_obj_set_style_text_color(speed_digit_labels[i], lv_color_hex(SPEED_UI_DIGIT_INITIAL_COLOR), 0);
        lv_obj_set_style_text_align(speed_digit_labels[i], LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_transform_scale(speed_digit_labels[i], SPEED_UI_DIGIT_TRANSFORM_SCALE, 0);
        lv_obj_set_style_transform_pivot_x(speed_digit_labels[i], LV_PCT(50), 0);
        lv_obj_set_style_transform_pivot_y(speed_digit_labels[i], LV_PCT(50), 0);
        lv_obj_align(speed_digit_labels[i], LV_ALIGN_CENTER, 0, 0);
    }
    update_speed_digits(0);

    lv_obj_t * unit = lv_label_create(speed_canvas);
    lv_label_set_text(unit, "km/h");
    lv_obj_set_style_text_font(unit, SPEED_UI_UNIT_FONT, 0);
    lv_obj_set_style_text_color(unit, lv_color_hex(SPEED_UI_UNIT_COLOR), 0);
    lv_obj_align_to(unit, speed_glow, LV_ALIGN_OUT_BOTTOM_MID, 0, SPEED_UI_UNIT_OFFSET_Y);

}

static void speed_ui_update(float speed)
{
    int32_t max_value = speed_range_max_value();
    if(max_value != last_speed_range_max) {
        apply_speed_range(max_value);
    }

    int32_t value = speed<0 ? -1 : round_speed(speed);
    if(value == last_speed_value) {
        return;
    }

    int32_t ring_value = LV_CLAMP(0, value, max_value);
    lv_arc_set_value(speed_progress, ring_value);
    update_speed_digits(value);

    int32_t quarter = max_value / 4;
    uint32_t color = value >= quarter * 3 ? SPEED_UI_HIGH_COLOR :
                     (value >= quarter * 2 ? SPEED_UI_MID_COLOR :
                      (value >= quarter ? SPEED_UI_LOW_COLOR : SPEED_UI_VERY_LOW_COLOR));
    if(color != last_speed_color) {
        lv_obj_set_style_arc_color(speed_progress, lv_color_hex(color), LV_PART_INDICATOR);
        for(int32_t i = 0; i < SPEED_UI_DIGIT_COUNT; i++) {
            lv_obj_set_style_text_color(speed_digit_labels[i], lv_color_hex(color), 0);
        }
        last_speed_color = color;
    }
    last_speed_value = value;
}

void speed_ui_set_position(int32_t x, int32_t y)
{
    if(speed_canvas_x == x && speed_canvas_y == y) {
        return;
    }

    speed_canvas_x = x;
    speed_canvas_y = y;
    if(speed_canvas != NULL) {
        lv_obj_set_pos(speed_canvas, x, y);
    }
}

void speed_ui_draw_at(float speed, int32_t x, int32_t y)
{
    if(speed_screen == NULL) {
        speed_ui_create();
    }

    speed_ui_set_position(x, y);
    if(lv_screen_active() != speed_screen) {
        lv_screen_load(speed_screen);
    }
    speed_ui_update(speed);
}

void speed_ui_draw_embedded_at(float speed, lv_obj_t * parent, int32_t x, int32_t y)
{
    if(parent == NULL) {
        return;
    }
    if(speed_screen == NULL) {
        speed_ui_create();
    }
    if(lv_obj_get_parent(speed_canvas) != parent) {
        lv_obj_set_parent(speed_canvas, parent);
    }
    speed_ui_set_position(x, y);
    lv_obj_clear_flag(speed_canvas, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(speed_canvas);
    speed_ui_update(speed);
}

void speed_ui_draw(float speed)
{
    speed_ui_draw_at(speed, speed_canvas_x, speed_canvas_y);
}

lv_obj_t * speed_ui_get_screen(void)
{
    if(speed_screen == NULL) {
        speed_ui_create();
    }
    return speed_screen;
}

lv_obj_t * speed_ui_get_canvas(void)
{
    if(speed_canvas == NULL) {
        speed_ui_create();
    }
    return speed_canvas;
}
