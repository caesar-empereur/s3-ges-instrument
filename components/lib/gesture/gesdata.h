#include "Arduino.h"

#ifndef GESDATA_H
#define GESDATA_H

typedef struct {
    /* data */
    int16_t roll;
    int16_t pitch;
    int16_t yaw;
    int16_t air_speed;
    int16_t ground_speed;
    int16_t altitude;

    int16_t air_speed_kont; //空速单位  节
    int16_t altitude_feet;  //高度单位  feet 英尺

    /*
     * 姿态界面用的浮点 roll/pitch（单位：度）。整数度会让地平线每次跳约 5 像素，
     * 绘制时 attitude_float_valid 非 0 就优先使用这两个值，否则退回整数字段。
     * attitude_float_valid 用 int16_t 是为了让后面的 float 自然对齐、结构体没有填充字节。
     */
    int16_t attitude_float_valid;
    float roll_f;
    float pitch_f;

    /*
     * 姿态界面顶部的 GPS 信息（左上角北斗卫星数/经度，右上角 GPS 卫星数/纬度）。
     * gps_fix_valid 为 0 时不显示。由 refresh-data 在取姿态数据时一并填入。
     */
    int16_t gps_fix_valid;
    int16_t gps_sat_num;
    int16_t beidou_sat_num;
    bool gps_speed_valid, gps_altitude_valid;
    float gps_latitude;
    float gps_longitude;
    /* 0=normal, 1=waiting for stationary gyro calibration, 2=range exceeded. */
    int16_t attitude_status;
    bool g_valid;
    float g_right, g_forward; // Felt inertial load, positive right and forward.
} ges_data_t;

#endif
