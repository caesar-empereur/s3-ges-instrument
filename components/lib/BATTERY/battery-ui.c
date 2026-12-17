#include "battery-ui.h"
#include "battery-config.h"
#include "../font/app-font.h"
#include "../i18n/i18n.h"
#include "../configui/config-save.h"
#include <stdio.h>

static lv_obj_t * s_overlay;
static bool s_direct_present;
static uint32_t s_last_revision;
static bool s_last_visible;
static bool s_last_warning;

uint32_t battery_ui_animation_frame(void)
{
    /* Keep the shared interface used by direct-present pages, without pulsing
     * or filling the solid battery background when external power is present. */
    return 0;
}

void battery_ui_draw(lv_layer_t * layer, const battery_status_t * status, int32_t x, int32_t y)
{
    if(!BATTERY_ENABLED || config_save_get(CONFIG_SAVE_BATTERY_DISPLAY) != BATTERY_DISPLAY_ON) return;
    const bool present = status->state == BATTERY_STATE_PRESENT_ESTIMATED;
    const bool low = present && status->percent < 10;
    const lv_color_t background = lv_color_hex(low ? 0xFF0000 : 0xFFFFFF);
    const lv_color_t foreground = lv_color_black();
    const int32_t body_width = BATTERY_UI_WIDTH;
    lv_draw_rect_dsc_t rect;
    lv_draw_rect_dsc_init(&rect);
    rect.bg_opa = LV_OPA_COVER;
    rect.bg_color = background;
    rect.radius = 0;
    rect.border_width = 2;
    rect.border_color = background;
    lv_area_t body = {x, y, x + body_width - 1, y + BATTERY_UI_HEIGHT - 1};
    lv_draw_rect(layer, &rect, &body);

    const int32_t percent_width = body_width - BATTERY_UI_VOLTAGE_WIDTH;
    const int32_t voltage_x = x + percent_width;
    if(status->state == BATTERY_STATE_ABSENT) {
        lv_draw_line_dsc_t slash;
        lv_draw_line_dsc_init(&slash);
        slash.p1.x = x + 9; slash.p1.y = y + BATTERY_UI_HEIGHT - 4;
        slash.p2.x = x + percent_width - 9; slash.p2.y = y + 3;
        slash.width = 2;
        slash.color = foreground;
        lv_draw_line(layer, &slash);
    }
    char text[8];
    if(present) snprintf(text, sizeof(text), "%u", (unsigned)status->percent);
    else snprintf(text, sizeof(text), "--");
    lv_draw_label_dsc_t label;
    lv_draw_label_dsc_init(&label);
    label.text = text;
    label.text_local = 1;
    label.font = &lv_font_montserrat_14;
    label.color = foreground;
    label.align = LV_TEXT_ALIGN_CENTER;
    const int32_t text_y = y + (BATTERY_UI_HEIGHT - lv_font_get_line_height(label.font)) / 2;
    lv_area_t text_area = {x + 3, text_y, x + percent_width - 4,
                          text_y + lv_font_get_line_height(label.font) - 1};
    lv_draw_label(layer, &label, &text_area);

    char voltage_text[12];
    if(present) {
        /* BAT NOW voltage, rounded to two decimal places. */
        const uint32_t voltage_cv = (status->sample_voltage_mv + 5U) / 10U;
        snprintf(voltage_text, sizeof(voltage_text), "%u.%02uV",
                 (unsigned)(voltage_cv / 100U),
                 (unsigned)(voltage_cv % 100U));
    }
    else {
        snprintf(voltage_text, sizeof(voltage_text), "--.--V");
    }
    label.text = voltage_text;
    lv_area_t voltage_text_area = {
        voltage_x + 2, text_y, x + body_width - 3,
        text_y + lv_font_get_line_height(label.font) - 1
    };
    lv_draw_label(layer, &label, &voltage_text_area);

    if(status->shutdown_warning) {
        const int32_t warning_x = (UI_W - BATTERY_UI_SHUTDOWN_WARNING_WIDTH) / 2;
        const int32_t warning_y = (UI_H - BATTERY_UI_SHUTDOWN_WARNING_HEIGHT) / 2;
        lv_draw_rect_dsc_t warning_rect;
        lv_draw_rect_dsc_init(&warning_rect);
        warning_rect.bg_opa = LV_OPA_COVER;
        warning_rect.bg_color = lv_color_hex(0xE00000);
        warning_rect.radius = 8;
        warning_rect.border_width = 3;
        warning_rect.border_color = lv_color_white();
        lv_area_t warning_area = {
            warning_x, warning_y,
            warning_x + BATTERY_UI_SHUTDOWN_WARNING_WIDTH - 1,
            warning_y + BATTERY_UI_SHUTDOWN_WARNING_HEIGHT - 1
        };
        lv_draw_rect(layer, &warning_rect, &warning_area);

        label.text = i18n_get(I18N_BATTERY_SHUTDOWN_SOON);
        label.font = &app_font_22;
        label.color = lv_color_white();
        const int32_t warning_text_y = warning_y +
            (BATTERY_UI_SHUTDOWN_WARNING_HEIGHT - lv_font_get_line_height(label.font)) / 2;
        lv_area_t warning_text_area = {
            warning_x + 8, warning_text_y,
            warning_x + BATTERY_UI_SHUTDOWN_WARNING_WIDTH - 9,
            warning_text_y + lv_font_get_line_height(label.font) - 1
        };
        lv_draw_label(layer, &label, &warning_text_area);
    }
}

static void overlay_draw(lv_event_t * event)
{
    battery_status_t status = battery_get_status();
    const int32_t battery_x = battery_ui_get_x(UI_W, UI_H);
    const int32_t battery_y =
        (int32_t)(UI_H * BATTERY_UI_CENTER_Y_RATIO) - BATTERY_UI_HEIGHT / 2;
    battery_ui_draw(lv_event_get_layer(event), &status, battery_x, battery_y);
}

int32_t battery_ui_get_x(int32_t width, int32_t height)
{
    /* Keep the former 44 px battery box's right edge while extending left. */
    const lv_font_t * font = LV_MIN(width, height) <= 300 ?
        &lv_font_montserrat_14 : &lv_font_montserrat_18;
    lv_point_t size;
    lv_text_get_size(&size, "L", font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    return (int32_t)(width * BATTERY_UI_X_RATIO) + size.x +
           BATTERY_UI_TRIMMED_LEFT_WIDTH + 44 - BATTERY_UI_WIDTH;
}

static void overlay_update(lv_timer_t * timer)
{
    (void)timer;
    if(s_direct_present || s_overlay == NULL) return;
    battery_status_t status = battery_get_status();
    bool visible = config_save_get(CONFIG_SAVE_BATTERY_DISPLAY) == BATTERY_DISPLAY_ON;
    if(status.revision != s_last_revision || visible != s_last_visible) {
        // Redraw only pixels occupied by the HUD, including the old
        // warning rectangle when it disappears. The overlay spans the screen.
        if(visible || s_last_visible) {
            int32_t x = battery_ui_get_x(UI_W, UI_H);
            int32_t y = (int32_t)(UI_H * BATTERY_UI_CENTER_Y_RATIO) - BATTERY_UI_HEIGHT / 2;
            lv_area_t icon = {x, y, x + BATTERY_UI_WIDTH - 1, y + BATTERY_UI_HEIGHT - 1};
            lv_obj_invalidate_area(s_overlay, &icon);
        }
        const bool warning = visible && status.shutdown_warning;
        if(warning || s_last_warning) {
            int32_t x = (UI_W - BATTERY_UI_SHUTDOWN_WARNING_WIDTH) / 2;
            int32_t y = (UI_H - BATTERY_UI_SHUTDOWN_WARNING_HEIGHT) / 2;
            lv_area_t box = {x, y, x + BATTERY_UI_SHUTDOWN_WARNING_WIDTH - 1,
                             y + BATTERY_UI_SHUTDOWN_WARNING_HEIGHT - 1};
            lv_obj_invalidate_area(s_overlay, &box);
        }
        s_last_warning = warning;
        s_last_revision = status.revision;
        s_last_visible = visible;
    }
}

void battery_ui_init(void)
{
    if(!BATTERY_ENABLED || s_overlay != NULL) return;
    s_overlay = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(s_overlay);
    lv_obj_remove_flag(s_overlay, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    /* Full-screen transparent draw surface: the battery stays at the top right,
     * while a low-voltage warning can be drawn in the center on LVGL pages. */
    lv_obj_set_size(s_overlay, UI_W, UI_H);
    lv_obj_set_pos(s_overlay, 0, 0);
    lv_obj_add_event_cb(s_overlay, overlay_draw, LV_EVENT_DRAW_MAIN, NULL);
    lv_timer_create(overlay_update, BATTERY_UI_ANIMATION_INTERVAL_MS, NULL);
}

void battery_ui_set_direct_present(bool active)
{
    if(s_direct_present == active) return;
    s_direct_present = active;
    if(s_overlay == NULL) return;
    if(active) lv_obj_add_flag(s_overlay, LV_OBJ_FLAG_HIDDEN);
    else {
        lv_obj_remove_flag(s_overlay, LV_OBJ_FLAG_HIDDEN);
        lv_obj_invalidate(s_overlay);
    }
}
