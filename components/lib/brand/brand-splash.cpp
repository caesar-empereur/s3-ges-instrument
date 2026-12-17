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
 * - 动画：椭圆和文字框淡入 -> 方波脉冲从左往右画出（带发光点）
 *         -> 上下两组弧线由内向外依次出现（信号扩散）-> 停留 -> 返回。
 */

LV_IMAGE_DECLARE(brand_logo_text_en);

namespace {

constexpr int32_t BRAND_BASE_SIZE = 480;   // 文字图片生成时的基准屏幕边长

// 颜色（取自设计图）
// 黑色背景：AMOLED 全屏白色电流很大，会触发欠压复位（Brownout），所以不用白底
constexpr uint32_t BRAND_COLOR_BG      = 0x000000;
constexpr uint32_t BRAND_COLOR_ELLIPSE_L = 0xE84A9C;   // 椭圆渐变：左侧粉紫
constexpr uint32_t BRAND_COLOR_ELLIPSE_R = 0xEE7A3A;   // 椭圆渐变：右侧橙色
constexpr uint32_t BRAND_COLOR_PULSE   = 0x00FFFF;   // 中间方波和弧线：青色（CYAN）
constexpr uint32_t BRAND_COLOR_BOX     = 0x87CEEB;   // 文字框边框：绿色
constexpr uint32_t BRAND_COLOR_TEXT    = 0xFFFFFF;   // 中文文字颜色

// 时间轴（毫秒）
constexpr uint32_t BRAND_FADE_MS        = 600;                    // 椭圆和文字淡入
constexpr uint32_t BRAND_PULSE_DELAY_MS = BRAND_FADE_MS + 100;    // 淡入完成后开始画脉冲
constexpr uint32_t BRAND_PULSE_MS       = 1600;                   // 脉冲从左到右
constexpr uint32_t BRAND_ARC_DELAY_MS   = BRAND_PULSE_DELAY_MS + BRAND_PULSE_MS;   // 脉冲画完后出现弧线
constexpr uint32_t BRAND_ARC_FADE_MS    = 300;                    // 每组弧线淡入时长
constexpr uint32_t BRAND_ARC_STAGGER_MS = 200;                    // 外圈比内圈晚出现
constexpr uint32_t BRAND_HOLD_MS        = 1000;                   // 全部画完后停留 1 秒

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
constexpr float BOX_CN_CY  = 0.702f;   // "泰莎光电"
constexpr float BOX_EN_CY  = 0.852f;   // "TAISHA OPTO"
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
constexpr int ELLIPSE_COLOR_PARTS = 32;   // 椭圆分成 32 段，每段一个颜色，拼出左粉右橙的渐变
constexpr int ARC_COUNT = 4;              // 0/1：内圈上下，2/3：外圈上下
constexpr int ARC_SEGMENTS = 24;

lv_obj_t * s_screen = nullptr;
lv_obj_t * s_cover = nullptr;
lv_obj_t * s_pulse_line = nullptr;
lv_obj_t * s_pulse_head = nullptr;
lv_obj_t * s_arcs[ARC_COUNT] = {};
int32_t s_head_size = 0;

// lv_line 只保存指针，点数组必须一直有效
lv_point_precise_t s_ellipse_points[ELLIPSE_SEGMENTS + 1];
lv_point_precise_t s_pulse_abs[PULSE_POINT_COUNT];
lv_point_precise_t s_arc_points[ARC_COUNT][ARC_SEGMENTS + 1];
lv_point_precise_t s_pulse_draw[PULSE_POINT_COUNT + 1];
float s_pulse_seg_len[PULSE_POINT_COUNT - 1];
float s_pulse_total_len = 0.0f;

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
    // lv_line 只能单色：分段画，每段按中点的横向位置在左右两色之间插值
    constexpr int per_part = ELLIPSE_SEGMENTS / ELLIPSE_COLOR_PARTS;
    for (int part = 0; part < ELLIPSE_COLOR_PARTS; part++) {
        const float mid = 2.0f * (float)M_PI * (part * per_part + per_part * 0.5f) / ELLIPSE_SEGMENTS;
        const uint8_t mix = (uint8_t)lroundf((cosf(mid) + 1.0f) * 0.5f * 255.0f);   // 右侧=255
        lv_obj_t * line = lv_line_create(parent);
        lv_obj_set_pos(line, 0, 0);
        lv_line_set_points(line, &s_ellipse_points[part * per_part], per_part + 1);
        lv_obj_set_style_line_color(line, lv_color_mix(lv_color_hex(BRAND_COLOR_ELLIPSE_R),
                                                       lv_color_hex(BRAND_COLOR_ELLIPSE_L), mix), 0);
        lv_obj_set_style_line_width(line, scale_px(2), 0);
        lv_obj_set_style_line_rounded(line, true, 0);
    }
}

/* 弧线：先隐藏（line_opa=0），脉冲画完后再淡入。 */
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
        s_arcs[i] = lv_line_create(parent);
        lv_obj_set_pos(s_arcs[i], 0, 0);
        lv_line_set_points(s_arcs[i], s_arc_points[i], ARC_SEGMENTS + 1);
        lv_obj_set_style_line_color(s_arcs[i], lv_color_hex(BRAND_COLOR_PULSE), 0);
        lv_obj_set_style_line_width(s_arcs[i], scale_px(4), 0);
        lv_obj_set_style_line_rounded(s_arcs[i], true, 0);
        lv_obj_set_style_line_opa(s_arcs[i], LV_OPA_TRANSP, 0);
    }
}

void arc_opa_anim_cb(void * var, int32_t value) {
    lv_obj_set_style_line_opa(static_cast<lv_obj_t *>(var), (lv_opa_t)value, 0);
}

void start_arc_fade(lv_obj_t * arc, uint32_t delay_ms) {
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, arc);
    lv_anim_set_values(&a, LV_OPA_TRANSP, LV_OPA_COVER);
    lv_anim_set_delay(&a, delay_ms);
    lv_anim_set_duration(&a, BRAND_ARC_FADE_MS);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    lv_anim_set_exec_cb(&a, arc_opa_anim_cb);
    lv_anim_start(&a);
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

void pulse_prepare_points() {
    s_pulse_total_len = 0.0f;
    for (int i = 0; i < PULSE_POINT_COUNT; i++) {
        s_pulse_abs[i].x = (float)map_x(PULSE_POINTS[i].x);
        s_pulse_abs[i].y = (float)map_y(PULSE_POINTS[i].y);
    }
    for (int i = 0; i < PULSE_POINT_COUNT - 1; i++) {
        const float dx = (float)(s_pulse_abs[i + 1].x - s_pulse_abs[i].x);
        const float dy = (float)(s_pulse_abs[i + 1].y - s_pulse_abs[i].y);
        s_pulse_seg_len[i] = sqrtf(dx * dx + dy * dy);
        s_pulse_total_len += s_pulse_seg_len[i];
    }
}

/* value 0..1000：按折线总长度画出前一段，末端放发光点。 */
void pulse_anim_cb(void * var, int32_t value) {
    (void)var;
    const float target = s_pulse_total_len * (float)value / 1000.0f;
    int n = 0;
    s_pulse_draw[n++] = s_pulse_abs[0];
    float walked = 0.0f;
    for (int i = 0; i < PULSE_POINT_COUNT - 1; i++) {
        const float seg = s_pulse_seg_len[i];
        if (walked + seg <= target) {
            s_pulse_draw[n++] = s_pulse_abs[i + 1];
            walked += seg;
            continue;
        }
        const float t = seg > 0.0f ? (target - walked) / seg : 0.0f;
        lv_point_precise_t p;
        p.x = s_pulse_abs[i].x + (s_pulse_abs[i + 1].x - s_pulse_abs[i].x) * t;
        p.y = s_pulse_abs[i].y + (s_pulse_abs[i + 1].y - s_pulse_abs[i].y) * t;
        s_pulse_draw[n++] = p;
        break;
    }
    if (n < 2) {
        s_pulse_draw[n++] = s_pulse_abs[0];
    }
    lv_line_set_points(s_pulse_line, s_pulse_draw, n);

    const lv_point_precise_t head = s_pulse_draw[n - 1];
    lv_obj_set_pos(s_pulse_head,
                   (int32_t)lroundf((float)head.x) - s_head_size / 2,
                   (int32_t)lroundf((float)head.y) - s_head_size / 2);
}

void pulse_anim_start_cb(lv_anim_t * a) {
    (void)a;
    lv_obj_remove_flag(s_pulse_line, LV_OBJ_FLAG_HIDDEN);
    lv_obj_remove_flag(s_pulse_head, LV_OBJ_FLAG_HIDDEN);
}

void pulse_anim_completed_cb(lv_anim_t * a) {
    (void)a;
    lv_obj_add_flag(s_pulse_head, LV_OBJ_FLAG_HIDDEN);
}

void cover_anim_cb(void * var, int32_t value) {
    lv_obj_set_style_bg_opa(static_cast<lv_obj_t *>(var), (lv_opa_t)value, 0);
}

}  // namespace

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

    // 2. 背景色遮罩盖住静态元素，淡出 = 静态元素淡入（避免多个对象各自半透明叠加）
    s_cover = create_plain_obj(s_screen);
    lv_obj_set_size(s_cover, w, h);
    lv_obj_set_pos(s_cover, 0, 0);
    lv_obj_set_style_bg_color(s_cover, lv_color_hex(BRAND_COLOR_BG), 0);
    lv_obj_set_style_bg_opa(s_cover, LV_OPA_COVER, 0);

    // 3. 脉冲线和发光点在遮罩之上，淡入完成后再显示
    pulse_prepare_points();
    s_pulse_line = lv_line_create(s_screen);
    lv_obj_set_pos(s_pulse_line, 0, 0);
    s_pulse_draw[0] = s_pulse_abs[0];
    s_pulse_draw[1] = s_pulse_abs[0];
    lv_line_set_points(s_pulse_line, s_pulse_draw, 2);
    lv_obj_set_style_line_color(s_pulse_line, lv_color_hex(BRAND_COLOR_PULSE), 0);
    lv_obj_set_style_line_width(s_pulse_line, scale_px(4), 0);
    lv_obj_set_style_line_rounded(s_pulse_line, true, 0);
    lv_obj_add_flag(s_pulse_line, LV_OBJ_FLAG_HIDDEN);

    create_arcs(s_screen);

    s_head_size = scale_px(10);
    s_pulse_head = create_plain_obj(s_screen);
    lv_obj_set_size(s_pulse_head, s_head_size, s_head_size);
    lv_obj_set_style_radius(s_pulse_head, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(s_pulse_head, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(s_pulse_head, lv_color_hex(BRAND_COLOR_PULSE), 0);
    lv_obj_set_style_shadow_width(s_pulse_head, scale_px(14), 0);
    lv_obj_set_style_shadow_spread(s_pulse_head, scale_px(2), 0);
    lv_obj_set_style_shadow_color(s_pulse_head, lv_color_hex(BRAND_COLOR_PULSE), 0);
    lv_obj_set_style_shadow_opa(s_pulse_head, LV_OPA_60, 0);
    lv_obj_add_flag(s_pulse_head, LV_OBJ_FLAG_HIDDEN);

    lv_screen_load(s_screen);
    lv_refr_now(NULL);

    lv_anim_t fade;
    lv_anim_init(&fade);
    lv_anim_set_var(&fade, s_cover);
    lv_anim_set_values(&fade, LV_OPA_COVER, LV_OPA_TRANSP);
    lv_anim_set_duration(&fade, BRAND_FADE_MS);
    lv_anim_set_path_cb(&fade, lv_anim_path_ease_out);
    lv_anim_set_exec_cb(&fade, cover_anim_cb);
    lv_anim_start(&fade);

    lv_anim_t pulse;
    lv_anim_init(&pulse);
    lv_anim_set_var(&pulse, s_pulse_line);
    lv_anim_set_values(&pulse, 0, 1000);
    lv_anim_set_delay(&pulse, BRAND_PULSE_DELAY_MS);
    lv_anim_set_duration(&pulse, BRAND_PULSE_MS);
    lv_anim_set_path_cb(&pulse, lv_anim_path_linear);
    lv_anim_set_exec_cb(&pulse, pulse_anim_cb);
    lv_anim_set_start_cb(&pulse, pulse_anim_start_cb);
    lv_anim_set_completed_cb(&pulse, pulse_anim_completed_cb);
    lv_anim_start(&pulse);

    // 内圈上下弧先出现，外圈稍后，像信号向外扩散
    start_arc_fade(s_arcs[0], BRAND_ARC_DELAY_MS);
    start_arc_fade(s_arcs[1], BRAND_ARC_DELAY_MS);
    start_arc_fade(s_arcs[2], BRAND_ARC_DELAY_MS + BRAND_ARC_STAGGER_MS);
    start_arc_fade(s_arcs[3], BRAND_ARC_DELAY_MS + BRAND_ARC_STAGGER_MS);

    const uint32_t total_ms = BRAND_ARC_DELAY_MS + BRAND_ARC_STAGGER_MS + BRAND_ARC_FADE_MS + BRAND_HOLD_MS;
    const uint32_t start = millis();
    while (millis() - start < total_ms) {
        lv_timer_handler();
        delay(5);
    }
    // 保证最终画面完整（动画回调已全部执行）
    lv_anim_delete(s_cover, cover_anim_cb);
    lv_anim_delete(s_pulse_line, pulse_anim_cb);
    lv_obj_add_flag(s_cover, LV_OBJ_FLAG_HIDDEN);
    pulse_anim_cb(s_pulse_line, 1000);
    lv_obj_add_flag(s_pulse_head, LV_OBJ_FLAG_HIDDEN);
    for (int i = 0; i < ARC_COUNT; i++) {
        lv_anim_delete(s_arcs[i], arc_opa_anim_cb);
        lv_obj_set_style_line_opa(s_arcs[i], LV_OPA_COVER, 0);
    }
    lv_timer_handler();
}

extern "C" void brand_splash_delete(void) {
    if (s_screen != nullptr && s_screen != lv_screen_active()) {
        lv_obj_delete(s_screen);
        s_screen = nullptr;
        s_cover = nullptr;
        s_pulse_line = nullptr;
        s_pulse_head = nullptr;
        for (int i = 0; i < ARC_COUNT; i++) {
            s_arcs[i] = nullptr;
        }
    }
}
