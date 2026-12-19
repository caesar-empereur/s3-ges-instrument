#ifndef GESTURE_UI_CONFIG_H
#define GESTURE_UI_CONFIG_H

#include "../configui/global_config.h"
#include <stdint.h>

#define WHITE_LV 0xFFFFFF
#define GREEN_LV 0x00FF00
#define CYAN_LV 0x00FFFF
#define DARKGREY_MORE_LV 0x3C3C3C

#define GES_SP_W_LV UI_W
#define GES_SP_H_LV UI_H

// #define GES_SP_W_LV 720
// #define GES_SP_H_LV 720

//是否开启航向圆盘
#define YAW_SP_COMPASS_SHOW_LV 1
#define LEFT_FLOAT_SP_SHOW_LV 1
#define RIGHT_FLOAT_SP_SHOW_LV 1

//整体颜色的 定义

// #define TWO_SP_SCALE_LINE_COLOR_LV WHITE_LV   //空速海拔控件的刻度线条颜色
// #define TWO_SP_SCALE_TEXT_COLOR_LV WHITE_LV   //空速海拔控件的刻度文字颜色
// #define TWO_SP_SCALE_LINE_BG_COLOR_LV DARKGREY_MORE_LV//空速海拔控件的背景颜色
// #define TWO_SP_FLOAT_BG_COLOR_LV DARKGREY_MORE_LV      //空速海拔控件的数字显示背景颜色
// #define TWO_SP_FLOAT_TEXT_COLOR_LV WHITE_LV    //空速海拔控件的数字显示文字颜色

// #define HORI_SP_COLOR_LV WHITE_LV             //中间姿态地平线的全部颜色

// #define YAW_SP_BG_COLOR_LV DARKGREY_MORE_LV           //航向圆盘控件的背景颜色
// #define YAW_SP_SCALE_LINE_COLOR_LV WHITE_LV   //航向圆盘控件的刻度线条颜色
// #define YAW_SP_SCALE_TEXT_COLOR_LV WHITE_LV   //航向圆盘控件的刻度文本颜色
// #define YAW_SP_NUM_TEXT_COLOR_LV WHITE_LV     //航向圆盘控件的数字文本颜色
// #define YAW_SP_NUM_TEXT_BG_COLOR_LV DARKGREY_MORE_LV     //航向圆盘控件的数字文本背景颜色


#define TWO_SP_SCALE_LINE_COLOR_LV GREEN_LV   //空速海拔控件的刻度线条颜色
#define TWO_SP_SCALE_TEXT_COLOR_LV GREEN_LV   //空速海拔控件的刻度文字颜色
#define TWO_SP_SCALE_LINE_BG_COLOR_LV DARKGREY_MORE_LV//空速海拔控件的背景颜色
#define TWO_SP_FLOAT_BG_COLOR_LV DARKGREY_MORE_LV      //空速海拔控件的数字显示背景颜色
#define TWO_SP_FLOAT_TEXT_COLOR_LV GREEN_LV    //空速海拔控件的数字显示文字颜色

#define HORI_SP_COLOR_LV GREEN_LV             //中间姿态地平线的全部颜色

#define YAW_SP_BG_COLOR_LV DARKGREY_MORE_LV           //航向圆盘控件的背景颜色
#define YAW_SP_SCALE_LINE_COLOR_LV GREEN_LV   //航向圆盘控件的刻度线条颜色
#define YAW_SP_SCALE_TEXT_COLOR_LV GREEN_LV   //航向圆盘控件的刻度文本颜色
#define YAW_SP_NUM_TEXT_COLOR_LV GREEN_LV     //航向圆盘控件的数字文本颜色
#define YAW_SP_NUM_TEXT_BG_COLOR_LV DARKGREY_MORE_LV     //航向圆盘控件的数字文本背景颜色

#define HORI_SP_H_LINE_COLOR_LV CYAN_LV


//左边空速跟右边海拔的 ui 宽高配置
// uint32_t SKY_COLOR = TFT_DARKCYAN, GROUND_COLOR = TFT_ORANGE;
// #define TWO_SP_BIG_SCALE_GAP_LV (GES_SP_H_LV/8)
#define TWO_SP_BIG_SCALE_GAP_LV ((GES_SP_H_LV==460?480:GES_SP_H_LV)/8) //2个垂直刻度的大刻度的间隔, 高度的一半 /2, 再 /4 刻度改成跟像素对应 高度 240, GAP=30, 高度320, GAP=40
#define TWO_SP_SMALL_SCALE_GAP_LV (TWO_SP_BIG_SCALE_GAP_LV/5) //2个垂直刻度的小刻度的间隔
// #define TWO_SP_WIDTH_LV (GES_SP_W_LV/6)
#define TWO_SP_WIDTH_LV ((GES_SP_W_LV==460?480:GES_SP_W_LV)/6) //2个垂直刻度的 SP 宽度
// #define TWO_SP_HEIGHT_LV ((GES_SP_H_LV/2)+((TWO_SP_BEGIN_DRAW_Y_LV)*2)) //2个垂直刻度的 SP 高度, 120+20, 160+20
#define TWO_SP_HEIGHT_LV (((GES_SP_H_LV==460?480:GES_SP_H_LV)/2)+((TWO_SP_BEGIN_DRAW_Y_LV)*2))
// #define TWO_SP_BIG_SCALE_WIDTH_LV ((GES_SP_W_LV)<=240?((TWO_SP_WIDTH_LV)*0.35):(TWO_SP_WIDTH_LV)*0.5) //2个垂直刻度的大刻度的宽度
// #define TWO_SP_SMALL_SCALE_WIDTH_LV ((GES_SP_W_LV)<=240?(TWO_SP_WIDTH_LV/5):(TWO_SP_WIDTH_LV/4)) //2个垂直刻度的小刻度的宽度
#define TWO_SP_BIG_SCALE_WIDTH_LV ((TWO_SP_WIDTH_LV)*0.35) //2个垂直刻度的大刻度的宽度
static inline int16_t TWO_SP_BIG_SCALE_LINE_WIDTH_LV(int16_t t){//2个垂直刻度的大刻度的线宽度
    (void)t;
    if(GES_SP_H_LV<240){
        return 1;
    } else if(GES_SP_H_LV>=240 && GES_SP_H_LV<=480){
        return 2;
    } else {
        return 3;
    }
}
#define TWO_SP_SMALL_SCALE_WIDTH_LV ((TWO_SP_WIDTH_LV)/5) //2个垂直刻度的小刻度的宽度
#define TWO_SP_BEGIN_DRAW_Y_LV 10      //2个垂直刻度的 SP 上下预留高度像素

// #define TWO_SP_MARGIN_TOP_LV (GES_SP_H_LV/4) //2个垂直刻度的 SP 的顶部外边距，就是到顶部屏幕边缘的距离
#define TWO_SP_MARGIN_TOP_LV ((GES_SP_H_LV==460?480:GES_SP_H_LV)/4)
#define TWO_SP_FLOAT_W_LV (TWO_SP_WIDTH_LV)
static inline int16_t TWO_SP_FLOAT_H_LV(int16_t t) {
    // return TWO_SP_FLOAT_W_LV * 0.5;
    (void)t;
    int16_t min_res = GES_SP_W_LV < GES_SP_H_LV ? GES_SP_W_LV : GES_SP_H_LV;
    int16_t font_size = min_res < 240 ? 1 : (min_res <= 500 ? 2 : 3);
    int16_t h = font_size + 1 == 1 ? 10 :
                font_size + 1 == 2 ? 14 :
                font_size + 1 == 3 ? 20 : 24;
    return h + h/4;
}

//中间姿态仪 ui 的配置
#define HORI_SP_SCALE_NUM_LV 5 //必须得是奇数
#define HORI_SP_SCROLL_BEGIN_Y_LV 10

//中间水平姿态刻度的像素间隔
static inline int16_t HORI_SP_SCALE_PIX_INTERVAL_LV(int16_t t) {
    (void)t;
    int16_t min_h = GES_SP_W_LV < GES_SP_H_LV ? GES_SP_W_LV : GES_SP_H_LV;
    if(min_h<=300){
        return 20;
    } else if(min_h<=400){
        return 30;
    } else if(min_h<720){
        return 40;
    } else {
        return 60;
    }
}

#define HORI_SP_SCALE_VALUE_INTERVAL_LV 5 //中间水平姿态 SP 的每个刻度的值间隔
#define HORI_SP_SCALE_PIX_RATE_LV ((HORI_SP_SCALE_PIX_INTERVAL_LV(0))/(HORI_SP_SCALE_VALUE_INTERVAL_LV))//值刻度与像素的滚动比率
// #define HORI_SP_CROWN_H_LV 30 //中间水平姿态 SP 顶部皇冠部分的高度
#define HORI_SP_CROWN_H_LV (GES_SP_H_LV/10)
// #define HORI_SP_CROWN_SCALE_LEN_LV ((GES_SP_H_LV)<240?(5):(10))// 皇冠部分的刻度长度
#define HORI_SP_CROWN_SCALE_LEN_LV ((GES_SP_H_LV)<240?(5):(GES_SP_H_LV*0.04))
// #define HORI_SP_CROWN_RADIUS_RATE_LV ((YAW_SP_COMPASS_SHOW_LV)==1?((GES_SP_H_LV)<=240?(0.9):(0.95)):(1))// 皇冠部分的刻度对半径的比率,不开启罗盘都是1，开启罗盘根据高度判断
static inline float HORI_SP_CROWN_RADIUS_RATE_LV(int16_t t) {
    (void)t;
    if(YAW_SP_COMPASS_SHOW_LV == 1){
        return GES_SP_H_LV <= 240 ? 0.9f : 0.95f;
    }
    return 1.0f;
}

#define HORI_SP_SCROLL_H_LV ((HORI_SP_SCALE_PIX_INTERVAL_LV(0))*(HORI_SP_SCALE_NUM_LV-1)+(HORI_SP_SCROLL_BEGIN_Y_LV)*2) //中间水平姿态 SP 滚动部分的高度
#define HORI_SP_WIDTH_LV (HORI_SP_SCROLL_H_LV) // 中间水平姿态 SP 的宽度
#define HORI_SP_HEIGHT_LV ((HORI_SP_SCROLL_H_LV)+(HORI_SP_CROWN_H_LV)) // 中间水平姿态 SP 的高度

// #define HORI_SP_LINE_WIDTH_LV ((GES_SP_H_LV) <= 240?(1):(3))
static inline int16_t HORI_SP_LINE_WIDTH_LV(int16_t t){
    (void)t;
    if(GES_SP_H_LV<=240){
        return 1;
    } else if(GES_SP_H_LV<=480){
        return 2;
    } else {
        return 3;
    }
}
// #define HORI_SP_SCALE_W_LV ((HORI_SP_WIDTH_LV) * 0.09)
#define HORI_SP_SCALE_W_LV ((HORI_SP_WIDTH_LV) * 0.12)   //中间水平姿态刻度的水平宽度
#define HORI_SP_SCALE_END_PAD_LV (HORI_SP_WIDTH_LV*0.35) //中间水平姿态 SP 的大小刻度的终点到左边的边距
#define HORI_SP_SCALE_L_BEGIN_LV (HORI_SP_SCALE_END_PAD_LV-HORI_SP_SCALE_W_LV) //中间水平姿态 SP Z左边的刻度的水平开始位置
#define HORI_SP_SCALE_R_BEGIN_LV (HORI_SP_WIDTH_LV-HORI_SP_SCALE_END_PAD_LV) //中间水平姿态 SP Z左边的刻度的水平开始位置
#define HORI_SP_TEXT_R_BEGIN_LV (HORI_SP_SCALE_R_BEGIN_LV+HORI_SP_SCALE_W_LV) //中间水平姿态 SP Z左边的刻度的水平开始位置

// #define HORI_SP_H_LINE_W_LV 20//姿态仪中间的横线
// #define HORI_SP_H_LINE_W_LV (GES_SP_W_LV*0.08)//姿态仪中间的横线
#define HORI_SP_H_LINE_W_LV (GES_SP_W_LV*0.07)//姿态仪中间的横线
#define HORI_SP_H_LINE_H_LV (GES_SP_H_LV*0.025)//姿态仪中间的横线

#define ELLIPSE_SP_W_GAP_LV ((GES_SP_H_LV)<(320)?((TWO_SP_WIDTH_LV)/4):((TWO_SP_WIDTH_LV)/4))
#define ELLIPSE_SP_W_LV ((GES_SP_W_LV)-(TWO_SP_WIDTH_LV)*2-2*(ELLIPSE_SP_W_GAP_LV))
static inline int16_t ELLIPSE_SP_H_LV(int16_t t) {
    (void)t;
    if(YAW_SP_COMPASS_SHOW_LV ==1){//只要开启航向罗盘, 高度则最高只能跟 2 边的空速一样高
        return TWO_SP_HEIGHT_LV;
    } else if(GES_SP_H_LV > GES_SP_W_LV){
        return TWO_SP_HEIGHT_LV;//如果是高度大于宽度，纵向足够长，则跟2边的sp高度一样
    } else {
        return TWO_SP_HEIGHT_LV * 1.2;
    }
}

static inline float ELLIPSE_SP_RADIUS_RATE_LV(int16_t t) {
    (void)t;
    if(GES_SP_H_LV > GES_SP_W_LV){
        return 1.0f;
    } else if(GES_SP_H_LV <= 200){
        return 1.1f;
    } else if(GES_SP_H_LV>=320){
        return 1.2f;
    } else {
        return 1.1f;
    }
}


//方向角度的 sp 高度, yaw 的浮动显示的宽度, 和高度
#define YAW_SP_BEGIN_X_LV 12   //左右2边留下的像素空隙
#define YAW_SP_H_LV (TWO_SP_FLOAT_H_LV(0) * 0.8)
#define YAW_SP_SC_VALUE_INTV_LV 30//显示的刻度间隔, 300, 330, 0, 30, 60 因此间隔是 30
#define YAW_SP_SC_PIXEL_INTV_LV ((GES_SP_W_LV-(YAW_SP_BEGIN_X_LV)*2)/4)//显示的刻度间隔对应的像素间隔是 60


#define YAW_FLOAT_W_LV (TWO_SP_FLOAT_W_LV) //底部航向罗盘上的固定数值框
#define YAW_FLOAT_H_LV (YAW_SP_H_LV * 1.5)

//底部的航向旋转控件
#define YAW_ROTATE_SP_BG_H_LV (GES_SP_H_LV/4-(TWO_SP_BEGIN_DRAW_Y_LV))//背景的 sp
#define YAW_ROTATE_SP_BG_W_LV (GES_SP_W_LV)
// #define YAW_ROTATE_SP_A_LV ((GES_SP_W_LV-TWO_SP_WIDTH_LV)>300?(300):(GES_SP_W_LV-TWO_SP_WIDTH_LV)) //横线
#define YAW_ROTATE_SP_A_LV (GES_SP_W_LV-2*TWO_SP_WIDTH_LV) //横线
// #define YAW_ROTATE_SP_A_LV (320) //横线
#define YAW_ROTATE_SP_B_LV ((GES_SP_H_LV/4)*(0.75)) //竖线
// #define YAW_ROTATE_SP_RADIUS_LV (YAW_ROTATE_SP_BG_H_LV)
#define YAW_ROTATE_SP_RADIUS_LV ((((YAW_ROTATE_SP_A_LV)*(YAW_ROTATE_SP_A_LV)) + 4.0 * ((YAW_ROTATE_SP_B_LV)*(YAW_ROTATE_SP_B_LV))) / (8.0 * (YAW_ROTATE_SP_B_LV)))
#define YAW_ROTATE_SP_POVIT_Y_LV (YAW_ROTATE_SP_RADIUS_LV - YAW_ROTATE_SP_B_LV) //前景的 sp 根据 y 坐标旋转
#define YAW_RORATE_SP_SCALE_BIG_LEN_LV (YAW_ROTATE_SP_RADIUS_LV * 0.09)
#define YAW_RORATE_SP_SCALE_SMALL_LEN_LV (YAW_ROTATE_SP_RADIUS_LV * 0.05)
#define YAW_RORATE_SP_SCALE_SMALL_GAP_LV 6
#define YAW_RORATE_SP_SCALE_BIG_GAP_LV 30
#define YAW_RORATE_SP_V_LINE_LEN_LV (YAW_ROTATE_SP_RADIUS_LV * 0.1)
#define YAW_RORATE_SP_V_LINE_W_LV (YAW_ROTATE_SP_RADIUS_LV * 0.2)
#define YAW_RORATE_SP_V_LINE_Y_LV (GES_SP_H_LV-YAW_ROTATE_SP_B_LV-YAW_RORATE_SP_V_LINE_LEN_LV)


#define YAW_RORATE_TEXT_SP_W_LV (YAW_ROTATE_SP_RADIUS_LV * 0.2)
#define YAW_RORATE_TEXT_SP_H_LV (YAW_ROTATE_SP_RADIUS_LV * 0.15)


//LVGL 绘制时使用的派生坐标，基础尺寸均来自上面的原姿态配置
#define GES_SP_MIN_LV ((GES_SP_W_LV) < (GES_SP_H_LV) ? (GES_SP_W_LV) : (GES_SP_H_LV))
#define GES_SP_MAX_LV ((GES_SP_W_LV) > (GES_SP_H_LV) ? (GES_SP_W_LV) : (GES_SP_H_LV))
#define GES_SP_CENTER_X_LV (GES_SP_W_LV * 0.5)
#define GES_SP_CENTER_Y_LV (GES_SP_H_LV * 0.5)

#define TWO_SP_COMPONENT_TOP_LV (TWO_SP_MARGIN_TOP_LV - TWO_SP_BEGIN_DRAW_Y_LV)
#define TWO_SP_SCALE_TOP_LV TWO_SP_MARGIN_TOP_LV
#define TWO_SP_SCALE_BOTTOM_LV (TWO_SP_COMPONENT_TOP_LV + TWO_SP_HEIGHT_LV - TWO_SP_BEGIN_DRAW_Y_LV)
#define TWO_SP_CENTER_Y_LV (TWO_SP_COMPONENT_TOP_LV + TWO_SP_HEIGHT_LV * 0.5)

#define HORI_SP_PIVOT_Y_LV (HORI_SP_CROWN_H_LV + HORI_SP_SCROLL_BEGIN_Y_LV + HORI_SP_SCALE_PIX_INTERVAL_LV(0) * 2.0)
#define HORI_SP_VIEW_TOP_LV (GES_SP_CENTER_Y_LV - HORI_SP_PIVOT_Y_LV)
#define HORI_SP_SCROLL_TOP_LV (HORI_SP_VIEW_TOP_LV + HORI_SP_CROWN_H_LV)
#define HORI_SP_SCROLL_BOTTOM_LV (HORI_SP_VIEW_TOP_LV + HORI_SP_HEIGHT_LV)
#define HORI_SP_SCALE_INNER_X_LV (HORI_SP_WIDTH_LV * 0.15)
#define HORI_SP_SCALE_OUTER_X_LV (HORI_SP_WIDTH_LV * 0.272222)
#define HORI_SP_SCALE_TEXT_X_LV (HORI_SP_WIDTH_LV * 0.4)
#define HORI_SP_H_LINE_GAP_LV (GES_SP_W_LV * 0.015625)
#define HORI_SP_CROWN_CENTER_Y_LV (HORI_SP_VIEW_TOP_LV + HORI_SP_HEIGHT_LV * 0.5)
#define HORI_SP_CROWN_RADIUS_LV (HORI_SP_HEIGHT_LV * 0.5)
#define HORI_SP_CROWN_SCALE_H_LV HORI_SP_CROWN_SCALE_LEN_LV

#define ELLIPSE_SP_X_LV ((GES_SP_W_LV - ELLIPSE_SP_W_LV) * 0.5)
#define ELLIPSE_SP_Y_LV ((GES_SP_H_LV - ELLIPSE_SP_H_LV(0)) * 0.5)
#define ELLIPSE_SP_RADIUS_LV (((ELLIPSE_SP_W_LV) > ELLIPSE_SP_H_LV(0) ? (ELLIPSE_SP_W_LV) : ELLIPSE_SP_H_LV(0)) * 0.5 * ELLIPSE_SP_RADIUS_RATE_LV(0))
#define ALL_HORI_SP_RADIUS_LV (GES_SP_MAX_LV * 0.7)

#define YAW_ROTATE_SP_TRIANGLE_TOP_LV (TWO_SP_COMPONENT_TOP_LV + TWO_SP_HEIGHT_LV)
#define YAW_ROTATE_SP_TRIANGLE_W_LV YAW_RORATE_SP_V_LINE_W_LV
#define YAW_ROTATE_SP_TRIANGLE_H_LV YAW_RORATE_SP_V_LINE_LEN_LV
#define YAW_ROTATE_SP_CENTER_Y_LV (YAW_ROTATE_SP_TRIANGLE_TOP_LV + YAW_ROTATE_SP_TRIANGLE_H_LV + YAW_ROTATE_SP_RADIUS_LV)
#define YAW_ROTATE_SP_BIG_SCALE_H_LV YAW_RORATE_SP_SCALE_BIG_LEN_LV
#define YAW_ROTATE_SP_SMALL_SCALE_H_LV YAW_RORATE_SP_SCALE_SMALL_LEN_LV
#define YAW_ROTATE_SP_TEXT_GAP_LV (GES_SP_MIN_LV * 0.016667)
#define YAW_ROTATE_SP_FLOAT_BOTTOM_GAP_LV (GES_SP_H_LV * 0.008333)
#define YAW_ROTATE_SP_FLOAT_Y_LV (GES_SP_H_LV - YAW_ROTATE_SP_FLOAT_BOTTOM_GAP_LV - TWO_SP_FLOAT_H_LV(0) * 0.5)

/*
 * 顶部横滚刻度（固定不动的弧形刻度 + 随 roll 沿弧滑动的红色指针）。
 * 刻度点：0、±10、±20、±30、±45、±60，其中 0/±30/±60 为大刻度并标数字。
 * 圆心与原来的皇冠刻度相同，指针方向与地平俯仰刻度的旋转方向一致。
 */
#define ROLL_SCALE_SHOW_LV 1
#define ROLL_SCALE_MAX_DEG_LV 60
#define ROLL_SCALE_COLOR_LV HORI_SP_COLOR_LV
#define ROLL_POINTER_COLOR_LV 0xFF2020
/* 横滚刻度线宽（像素）：弧线、大刻度、小刻度。 */
#define ROLL_SCALE_ARC_W_LV (GES_SP_H_LV >= 400 ? 2 : 1)
#define ROLL_SCALE_BIG_W_LV (GES_SP_H_LV >= 400 ? 2 : 1)
#define ROLL_SCALE_SMALL_W_LV 1
#define ROLL_SCALE_CENTER_Y_LV HORI_SP_CROWN_CENTER_Y_LV
#define ROLL_SCALE_RADIUS_LV (GES_SP_H_LV * 0.28)
#define ROLL_SCALE_BIG_LEN_LV (GES_SP_H_LV * 0.035)
#define ROLL_SCALE_SMALL_LEN_LV (GES_SP_H_LV * 0.02)
#define ROLL_SCALE_TEXT_GAP_LV (GES_SP_H_LV * 0.022)
#define ROLL_POINTER_W_LV (GES_SP_H_LV * 0.04)
#define ROLL_POINTER_H_LV (GES_SP_H_LV * 0.032)
/* 横滚角数值显示在弧顶下方（指针下面）。 */
#define ROLL_VALUE_Y_LV (ROLL_SCALE_CENTER_Y_LV - ROLL_SCALE_RADIUS_LV + ROLL_POINTER_H_LV + GES_SP_H_LV * 0.04)

/*
 * GPS 信息放在第二、第三行：左侧 BDST/GPST，右侧 LON/LAT，同一行水平对齐。
 * 标题一直显示，数值只在定位有效时显示；右上角留给电池。
 */
#define GPS_INFO_SHOW_LV 1
#define GPS_INFO_COLOR_LV TWO_SP_SCALE_TEXT_COLOR_LV
/* 左边距：左上角是圆角，留大一点；右边距：右上角数值较长，尽量靠右。 */
#define GPS_INFO_MARGIN_X_LV (GES_SP_W_LV * 0.06)
#define GPS_INFO_RIGHT_MARGIN_X_LV (GES_SP_W_LV * 0.02)
#define GPS_INFO_RIGHT_COL_X_LV (GES_SP_W_LV * 0.76)
#define GPS_INFO_LINE1_Y_LV (GES_SP_H_LV * 0.041667)
#define GPS_INFO_LINE_GAP_LV (GES_SP_H_LV * 0.054)
#define GPS_INFO_LINE2_Y_LV (GPS_INFO_LINE1_Y_LV + GPS_INFO_LINE_GAP_LV)
#define GPS_INFO_LINE3_Y_LV (GPS_INFO_LINE2_Y_LV + GPS_INFO_LINE_GAP_LV)
#define GPS_INFO_LINE4_Y_LV (GPS_INFO_LINE3_Y_LV + GPS_INFO_LINE_GAP_LV)
/* 经纬度小数位（0~5）。4 位约 11 米精度，留出位置给 ANAV。 */
#define GPS_INFO_COORD_DECIMALS_LV 4
/* 航向框两侧的 LNAV / ANAV：字体、与航向框的间距、所在行（与航向框同高）。 */
#define GPS_INFO_NAV_FONT_LV (&lv_font_montserrat_18)
#define GPS_INFO_NAV_GAP_LV (GES_SP_W_LV * 0.015)
#define GPS_INFO_NAV_Y_LV GPS_INFO_LINE1_Y_LV

#define GES_LINE_W_LV HORI_SP_LINE_WIDTH_LV(0)
#define GES_TEXT_PAD_LV (GES_SP_W_LV * 0.010417)
#define GES_UNIT_Y_LV (GES_SP_H_LV * 0.833333)
/* 左下角 / 右下角标识文字及所在行（单位文字下面一行）。 */
#define GES_BOTTOM_LEFT_TAG_LV "SPD"
#define GES_BOTTOM_RIGHT_TAG_LV "ALT"
#define GES_BOTTOM_TAG_Y_LV (GES_UNIT_Y_LV + GES_SP_H_LV * 0.055)
#define GES_COLOR_BORDER_LV WHITE_LV

#endif
