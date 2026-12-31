#include "brand-splash.h"

#include <Arduino.h>
#include <lvgl.h>
#include <math.h>

#include "../font/app-font.h"
#include "../i18n/i18n.h"

/*
 * 品牌启动画面，按设计图比例布局：
 * - 设计图的外框就是屏幕；所有坐标都按"屏幕边长 = 1"归一化，运行时乘以 min(宽, 高)，
 *   非正方形屏幕居中显示；
 * - "泰莎光电"用工程字库 app_font_28 显示（文字在 i18n/translations.csv 的 BRAND_NAME_CN）；
 * - "TAISHA OPTO"是预渲染的加粗图片（brand-logo-images.c，按 480x480 生成），其他尺寸屏幕按比例缩放；
 */

LV_IMAGE_DECLARE(brand_logo_text_en);

namespace {

constexpr int32_t BRAND_BASE_SIZE = 480;   // 文字图片生成时的基准屏幕边长

// 颜色（取自设计图）
// 黑色背景：AMOLED 全屏白色电流很大，会触发欠压复位（Brownout），所以不用白底
constexpr uint32_t BRAND_COLOR_BG      = 0x000000;
constexpr uint32_t BRAND_COLOR_PULSE   = 0x00FFFF;   // 中间方波和弧线：青色（CYAN）
constexpr uint32_t BRAND_COLOR_BOX     = 0x87CEEB;   // 文字框边框：绿色
constexpr uint32_t BRAND_COLOR_TEXT    = 0xFFFFFF;   // 中文文字颜色

constexpr uint32_t BRAND_HOLD_MS = 1000;

// 布局（归一化到屏幕边长）
constexpr float ELLIPSE_CX = 0.500f;
constexpr float ELLIPSE_CY = 0.374f;
constexpr float ELLIPSE_RX = 0.419f;
constexpr float ELLIPSE_RY = 0.203f;

// 弧线：圆心和半径（归一化），上弧 222°~318°，下弧 42°~138°（屏幕坐标，y 向下，270° 朝上）
constexpr float ARC_CX       = 0.500f;
constexpr float ARC_CY       = 0.378f;
constexpr float ARC_R_INNER  = 0.1155f;
constexpr float ARC_R_OUTER  = 0.1638f;
constexpr float ARC_HALF_DEG = 48.0f;

constexpr float BOX_W      = 0.420f;
constexpr float BOX_H      = 0.116f;
constexpr float BOX_CX     = 0.500f;
constexpr float BOX_CN_CY  = 0.702f;
constexpr float BOX_EN_CY  = 0.852f;
constexpr float BOX_RADIUS = 0.016f;

struct NormPoint {
    float x;
    float y;
};

// 方波脉冲：左侧平线 -> 两个方波 -> 右侧平线
constexpr NormPoint PULSE_POINTS[] = {
    {0.2287f, 0.4129f},
    {0.3912f, 0.4129f},
    {0.3912f, 0.3404f},
    {0.4637f, 0.3404f},
    {0.4637f, 0.4129f},
    {0.5349f, 0.4129f},
    {0.5349f, 0.3404f},
    {0.6182f, 0.3404f},
    {0.6182f, 0.4129f},
    {0.7968f, 0.4129f},
};
constexpr int PULSE_POINT_COUNT = sizeof(PULSE_POINTS) / sizeof(PULSE_POINTS[0]);
constexpr int ELLIPSE_SEGMENTS = 96;
constexpr int ARC_COUNT = 4;              // 0/1：内圈上下，2/3：外圈上下
constexpr int ARC_SEGMENTS = 24;

lv_obj_t * s_screen = nullptr;
// lv_line 只保存指针，点数组必须一直有效
lv_point_precise_t s_ellipse_points[ELLIPSE_SEGMENTS + 1];
lv_point_precise_t s_pulse_abs[PULSE_POINT_COUNT];
lv_point_precise_t s_arc_points[ARC_COUNT][ARC_SEGMENTS + 1];
int32_t s_side = BRAND_BASE_SIZE;
int32_t s_off_x = 0;
int32_t s_off_y = 0;

int32_t map_x(float n) { return s_off_x + (int32_t)lroundf(n * s_side); }
int32_t map_y(float n) { return s_off_y + (int32_t)lroundf(n * s_side); }
int32_t map_len(float n) { return (int32_t)lroundf(n * s_side); }
int32_t scale_px(int32_t px_at_base) {
    int32_t v = (int32_t)lroundf((float)px_at_base * s_side / BRAND_BASE_SIZE);
    return v < 1 ? 1 : v;
}

lv_obj_t * create_plain_obj(lv_obj_t * parent) {
    lv_obj_t * obj = lv_obj_create(parent);
    lv_obj_remove_style_all(obj);
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_CLICKABLE);
    return obj;
}

void create_ellipse(lv_obj_t * parent) {
    const float cx = (float)map_x(ELLIPSE_CX);
    const float cy = (float)map_y(ELLIPSE_CY);
    const float rx = ELLIPSE_RX * s_side;
    const float ry = ELLIPSE_RY * s_side;
    for (int i = 0; i <= ELLIPSE_SEGMENTS; i++) {
        const float a = 2.0f * (float)M_PI * i / ELLIPSE_SEGMENTS;
        s_ellipse_points[i].x = cx + rx * cosf(a);
        s_ellipse_points[i].y = cy + ry * sinf(a);
    }
    lv_obj_t *line = lv_line_create(parent);
    lv_obj_set_pos(line, 0, 0);
    lv_line_set_points(line, s_ellipse_points, ELLIPSE_SEGMENTS + 1);
    lv_obj_set_style_line_color(line, lv_color_hex(BRAND_COLOR_PULSE), 0);
    lv_obj_set_style_line_width(line, scale_px(2), 0);
    lv_obj_set_style_line_rounded(line, true, 0);
}

void create_arcs(lv_obj_t * parent) {
    const float cx = (float)map_x(ARC_CX);
    const float cy = (float)map_y(ARC_CY);
    const float radius[ARC_COUNT] = {ARC_R_INNER, ARC_R_INNER, ARC_R_OUTER, ARC_R_OUTER};
    const float center_deg[ARC_COUNT] = {270.0f, 90.0f, 270.0f, 90.0f};
    for (int i = 0; i < ARC_COUNT; i++) {
        const float r = radius[i] * s_side;
        for (int k = 0; k <= ARC_SEGMENTS; k++) {
            const float deg = center_deg[i] - ARC_HALF_DEG + 2.0f * ARC_HALF_DEG * k / ARC_SEGMENTS;
            const float a = deg * (float)M_PI / 180.0f;
            s_arc_points[i][k].x = cx + r * cosf(a);
            s_arc_points[i][k].y = cy + r * sinf(a);
        }
        lv_obj_t *arc = lv_line_create(parent);
        lv_obj_set_pos(arc, 0, 0);
        lv_line_set_points(arc, s_arc_points[i], ARC_SEGMENTS + 1);
        lv_obj_set_style_line_color(arc, lv_color_hex(BRAND_COLOR_PULSE), 0);
        lv_obj_set_style_line_width(arc, scale_px(4), 0);
        lv_obj_set_style_line_rounded(arc, true, 0);
    }
}

/* 文字框：外层黄色底 + 内层背景色，露出的一圈就是边框。text_img 为空时只画框。 */
lv_obj_t * create_text_box(lv_obj_t * parent, float cy_norm, const lv_image_dsc_t * text_img) {
    const int32_t w = map_len(BOX_W);
    const int32_t h = map_len(BOX_H);
    const int32_t border = scale_px(2);
    const int32_t radius = map_len(BOX_RADIUS);
    const int32_t cx = map_x(BOX_CX);
    const int32_t cy = map_y(cy_norm);

    lv_obj_t * outer = create_plain_obj(parent);
    lv_obj_set_size(outer, w, h);
    lv_obj_set_pos(outer, cx - w / 2, cy - h / 2);
    lv_obj_set_style_radius(outer, radius, 0);
    lv_obj_set_style_bg_opa(outer, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(outer, lv_color_hex(BRAND_COLOR_BOX), 0);

    lv_obj_t * inner = create_plain_obj(outer);
    lv_obj_set_size(inner, w - 2 * border, h - 2 * border);
    lv_obj_center(inner);
    lv_obj_set_style_radius(inner, radius > border ? radius - border : 0, 0);
    lv_obj_set_style_bg_opa(inner, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(inner, lv_color_hex(BRAND_COLOR_BG), 0);

    if (text_img == nullptr) {
        return outer;
    }
    lv_obj_t * img = lv_image_create(parent);
    lv_image_set_src(img, text_img);
    if (s_side != BRAND_BASE_SIZE) {
        lv_image_set_scale(img, (uint32_t)(256 * s_side / BRAND_BASE_SIZE));
    }
    // 缩放围绕图片中心进行，所以按原始尺寸居中即可
    lv_obj_set_pos(img, cx - (int32_t)text_img->header.w / 2, cy - (int32_t)text_img->header.h / 2);
    return outer;
}

} // namespace

extern "C" void brand_splash_show(void) {
    lv_display_t * disp = lv_display_get_default();
    const int32_t w = lv_display_get_horizontal_resolution(disp);
    const int32_t h = lv_display_get_vertical_resolution(disp);
    s_side = w < h ? w : h;
    s_off_x = (w - s_side) / 2;
    s_off_y = (h - s_side) / 2;

    s_screen = lv_obj_create(NULL);
    lv_obj_remove_flag(s_screen, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(s_screen, lv_color_hex(BRAND_COLOR_BG), 0);
    lv_obj_set_style_bg_opa(s_screen, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_screen, 0, 0);
    lv_obj_set_style_pad_all(s_screen, 0, 0);

    // 1. 静态元素：椭圆 + 两个文字框
    create_ellipse(s_screen);
    lv_obj_t * cn_box = create_text_box(s_screen, BOX_CN_CY, nullptr);
    lv_obj_t * cn_label = lv_label_create(cn_box);
    lv_label_set_text(cn_label, i18n_get(I18N_BRAND_NAME_CN));
    lv_obj_set_style_text_font(cn_label, &app_font_28, 0);
    lv_obj_set_style_text_color(cn_label, lv_color_hex(BRAND_COLOR_TEXT), 0);
    lv_obj_center(cn_label);
    create_text_box(s_screen, BOX_EN_CY, &brand_logo_text_en);

    lv_obj_t *creator = lv_label_create(s_screen);
    lv_label_set_text_static(creator, i18n_get(I18N_BRAND_CREATOR));
    lv_obj_set_style_text_font(creator, &app_font_18, 0);
    lv_obj_set_style_text_color(creator, lv_color_hex(BRAND_COLOR_BOX), 0);
    lv_obj_align(creator, LV_ALIGN_BOTTOM_MID, 0, -scale_px(6));

    for (int i = 0; i < PULSE_POINT_COUNT; i++) {
        s_pulse_abs[i].x = map_x(PULSE_POINTS[i].x);
        s_pulse_abs[i].y = map_y(PULSE_POINTS[i].y);
    }
    lv_obj_t *pulse = lv_line_create(s_screen);
    lv_obj_set_pos(pulse, 0, 0);
    lv_line_set_points(pulse, s_pulse_abs, PULSE_POINT_COUNT);
    lv_obj_set_style_line_color(pulse, lv_color_hex(BRAND_COLOR_PULSE), 0);
    lv_obj_set_style_line_width(pulse, scale_px(4), 0);
    lv_obj_set_style_line_rounded(pulse, true, 0);
    create_arcs(s_screen);

    lv_screen_load(s_screen);
    lv_refr_now(NULL);

    delay(BRAND_HOLD_MS);
}

extern "C" void brand_splash_delete(void) {
    if (s_screen != nullptr && s_screen != lv_screen_active()) {
        lv_obj_delete(s_screen);
        s_screen = nullptr;
    }
}
