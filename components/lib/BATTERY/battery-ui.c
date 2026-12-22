#include "battery-ui.h"
#include "battery-policy.h"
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

// One shared overlay for LVGL pages and the direct attitude canvas.
// Frame zero means hidden, including the final repaint that clears the badge.
enum { PLUG_RADIUS = 60, PLUG_FRAME_MS = 40 };
static uint32_t plug_frame;

uint32_t battery_ui_animation_frame(void)
{
    return plug_frame;
}

void battery_ui_plug_tick(bool show, uint32_t elapsed_ms)
{
    uint32_t frame = show ? 1 + elapsed_ms / PLUG_FRAME_MS : 0;
    if(frame == plug_frame) return;
    const bool visibility_changed = !frame || !plug_frame;
    plug_frame = frame;
    if(!s_direct_present && s_overlay) {
        lv_area_t dirty = {UI_W/2-PLUG_RADIUS-2, UI_H/2-PLUG_RADIUS-2,
                           UI_W/2+PLUG_RADIUS+1, UI_H/2+PLUG_RADIUS+1};
        lv_obj_invalidate_area(s_overlay, &dirty);
        if(visibility_changed && battery_get_status().low_warning) {
            dirty.x1 = (UI_W-BATTERY_UI_SHUTDOWN_WARNING_WIDTH)/2;
            dirty.x2 = dirty.x1 + BATTERY_UI_SHUTDOWN_WARNING_WIDTH - 1;
            lv_obj_invalidate_area(s_overlay, &dirty);
        }
    }
}

static void plug_draw(lv_layer_t *layer)
{
    const int x = UI_W/2, y = UI_H/2;
    const int elapsed = (plug_frame-1)*PLUG_FRAME_MS;
    const int fade = LV_CLAMP(0, LV_MIN(elapsed+PLUG_FRAME_MS, BATTERY_PLUG_MS-elapsed), 200);
    const lv_opa_t opacity = 255*fade/200;
    lv_area_t disk = {x-PLUG_RADIUS, y-PLUG_RADIUS, x+PLUG_RADIUS-1, y+PLUG_RADIUS-1};
    lv_draw_rect_dsc_t bg;
    lv_draw_rect_dsc_init(&bg);
    bg.radius = LV_RADIUS_CIRCLE;
    bg.bg_color = lv_color_hex(0x051D1A);
    bg.bg_opa = opacity*2/3;
    lv_draw_rect(layer, &bg, &disk);

    lv_draw_arc_dsc_t ring;
    lv_draw_arc_dsc_init(&ring);
    ring.center.x = x;
    ring.center.y = y;
    ring.radius = PLUG_RADIUS-2;
    ring.width = 5;
    ring.start_angle = 0;
    ring.end_angle = 360;
    ring.color = lv_color_hex(0x34F59D);
    ring.opa = opacity/2;
    lv_draw_arc(layer, &ring);
    ring.rounded = 1;
    ring.start_angle = (270 + elapsed*360/1000) % 360;
    ring.end_angle = ring.start_angle + 108;
    ring.opa = opacity;
    ring.color = lv_color_hex(0x67FFC5);
    lv_draw_arc(layer, &ring);

    lv_draw_triangle_dsc_t bolt;
    lv_draw_triangle_dsc_init(&bolt);
    bolt.opa = opacity;
    bolt.color = lv_color_hex(0x51FFB0);
    bolt.p[0] = (lv_point_precise_t){x+10,y-34};
    bolt.p[1] = (lv_point_precise_t){x-23,y+5};
    bolt.p[2] = (lv_point_precise_t){x,y+5};
    lv_draw_triangle(layer, &bolt);
    bolt.p[0] = (lv_point_precise_t){x-10,y+34};
    bolt.p[1] = (lv_point_precise_t){x+23,y-5};
    bolt.p[2] = (lv_point_precise_t){x,y-5};
    lv_draw_triangle(layer, &bolt);
}

void battery_ui_draw(lv_layer_t * layer, const battery_status_t * status, int32_t x, int32_t y)
{
    if(!BATTERY_ENABLED) return;
    if(plug_frame && !status->shutdown_warning) plug_draw(layer);
    const bool present = status->state == BATTERY_STATE_PRESENT_ESTIMATED;
    const bool low = present && status->percent < 10;
    if(!low && config_save_get(CONFIG_SAVE_BATTERY_DISPLAY) != BATTERY_DISPLAY_ON) return;
    const lv_color_t ink = status->external_power_present ? lv_color_hex(0x36F69A) :
                           low ? lv_color_hex(0xFF4545) : lv_color_white();
    const lv_area_t body = {x, y, x + BATTERY_UI_WIDTH - 1, y + BATTERY_UI_HEIGHT - 1};
    lv_draw_rect_dsc_t rect;
    lv_draw_rect_dsc_init(&rect);
    rect.radius = LV_RADIUS_CIRCLE;
    rect.bg_opa = LV_OPA_TRANSP;
    rect.border_width = 2;
    rect.border_color = ink;
    lv_draw_rect(layer, &rect, &body);

    char text[8];
    if(present) snprintf(text, sizeof(text), "%u", (unsigned)status->percent);
    else snprintf(text, sizeof(text), "--");
    lv_draw_label_dsc_t label;
    lv_draw_label_dsc_init(&label);
    label.text = text;
    label.text_local = 1;
    label.font = &lv_font_montserrat_14;
    label.align = LV_TEXT_ALIGN_CENTER;
    const int32_t text_y = y + (BATTERY_UI_HEIGHT - lv_font_get_line_height(label.font)) / 2;
    const lv_area_t text_area = {x, text_y, body.x2, text_y + lv_font_get_line_height(label.font) - 1};

    // Clip the same capsule and centered glyphs at the charge boundary.
    // Preserve the caller's clip, including partial LVGL flushes.
    const lv_area_t saved = layer->_clip_area;
    const int split = x + 2 + (present ? ((BATTERY_UI_WIDTH - 4) * status->percent + 50) / 100 : 0);
    if(present && status->percent && saved.x1 < split) {
        layer->_clip_area.x2 = LV_MIN(saved.x2, split - 1);
        rect.bg_opa = LV_OPA_COVER;
        rect.bg_color = ink;
        rect.border_width = 0;
        lv_draw_rect(layer, &rect, &body);
        label.color = lv_color_black();
        lv_draw_label(layer, &label, &text_area);
    }
    if(saved.x2 >= split) {
        layer->_clip_area.x2 = saved.x2;
        layer->_clip_area.x1 = LV_MAX(saved.x1, split);
        label.color = ink;
        lv_draw_label(layer, &label, &text_area);
    }
    layer->_clip_area = saved;

    if(status->shutdown_warning || (status->low_warning && !plug_frame)) {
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

        char alert[48];
        snprintf(alert, sizeof(alert), LV_SYMBOL_WARNING "   " LV_SYMBOL_BATTERY_EMPTY "   %u%%",
                 (unsigned)status->percent);
        label.text = status->shutdown_warning ? i18n_get(I18N_BATTERY_SHUTDOWN_SOON) : alert;
        label.font = status->shutdown_warning ? &app_font_22 : &lv_font_montserrat_18;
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
    bool visible = config_save_get(CONFIG_SAVE_BATTERY_DISPLAY) == BATTERY_DISPLAY_ON ||
                   (status.state == BATTERY_STATE_PRESENT_ESTIMATED && status.percent < 10);
    if(status.revision != s_last_revision || visible != s_last_visible) {
        // Redraw only pixels occupied by the HUD, including the old
        // warning rectangle when it disappears. The overlay spans the screen.
        if(visible || s_last_visible) {
            int32_t x = battery_ui_get_x(UI_W, UI_H);
            int32_t y = (int32_t)(UI_H * BATTERY_UI_CENTER_Y_RATIO) - BATTERY_UI_HEIGHT / 2;
            lv_area_t icon = {x, y, x + BATTERY_UI_WIDTH - 1, y + BATTERY_UI_HEIGHT - 1};
            lv_obj_invalidate_area(s_overlay, &icon);
        }
        const bool warning = status.shutdown_warning || status.low_warning;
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

// Keep the center clear of the ring and leave 22 px at each screen edge.
enum { POWER_RADIUS = 218, POWER_WIDTH = 64, POWER_START = 270 };
static lv_obj_t *power_cover;
static uint16_t sweep;
static void power_draw(lv_event_t *event)
{
    lv_layer_t *layer = lv_event_get_layer(event);
    const int cx = UI_W / 2, cy = UI_H / 2;
    const int r = 60;
    lv_draw_arc_dsc_t arc;
    lv_draw_arc_dsc_init(&arc);
    arc.center.x = cx;
    arc.center.y = cy;
    arc.radius = POWER_RADIUS;
    arc.width = POWER_WIDTH;
    arc.start_angle = 0;
    arc.end_angle = 360;
    arc.color = lv_color_hex(0x32201E);
    lv_draw_arc(layer, &arc);
    if(sweep) {
        // Flat ends keep the last gap open until the actual end of the hold.
        arc.start_angle = POWER_START;
        arc.end_angle = POWER_START + sweep;
        arc.rounded = 0;
        arc.color = lv_color_hex(0xFF481A);
        lv_draw_arc(layer, &arc);
    }

    arc.radius = r;
    arc.width = 11;
    arc.rounded = 1;
    arc.start_angle = 308;
    arc.end_angle = 232;
    arc.color = lv_color_white();
    lv_draw_arc(layer, &arc);

    lv_draw_line_dsc_t line;
    lv_draw_line_dsc_init(&line);
    line.p1.x = line.p2.x = cx;
    line.p1.y = cy - r;
    line.p2.y = cy - r / 6;
    line.round_start = line.round_end = 1;
    line.width = arc.width;
    line.opa = arc.opa;
    line.color = arc.color;
    lv_draw_line(layer, &line);
}

void battery_ui_power_frame(bool show, uint16_t degrees)
{
    if(!show) {
        if(power_cover) lv_obj_delete(power_cover);
        power_cover = NULL;
        return;
    }
    if(!power_cover) {
        power_cover = lv_obj_create(lv_layer_sys());
        lv_obj_remove_style_all(power_cover);
        lv_obj_set_size(power_cover, UI_W, UI_H);
        lv_obj_set_style_bg_color(power_cover, lv_color_black(), 0);
        lv_obj_set_style_bg_opa(power_cover, LV_OPA_COVER, 0);
        lv_obj_add_event_cb(power_cover, power_draw, LV_EVENT_DRAW_MAIN, NULL);
        lv_obj_invalidate(power_cover);
    } else if(degrees == sweep) {
        return;
    } else if(degrees < sweep || degrees - sweep > 45) {
        // A new countdown or a long frame stall can span several quadrants.
        lv_obj_invalidate(power_cover);
    } else {
        // Repaint only the advancing sector, including its antialiased edge.
        lv_area_t dirty;
        int start = (POWER_START + sweep) % 360;
        lv_draw_arc_get_area(UI_W/2, UI_H/2, POWER_RADIUS, start,
                             start + degrees - sweep, POWER_WIDTH, false, &dirty);
        dirty.x1 -= 3;
        dirty.y1 -= 3;
        dirty.x2 += 3;
        dirty.y2 += 3;
        lv_obj_invalidate_area(power_cover, &dirty);
    }
    sweep = degrees;
    lv_refr_now(NULL);
}
