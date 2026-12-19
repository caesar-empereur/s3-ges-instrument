#include <stdint.h>
#include <stdbool.h>

#ifndef GPSDATA_H
#define GPSDATA_H

typedef struct {
    /* data */
    bool fix_valid; // RMC fix is valid and position data is still fresh
    bool heading_valid;
    bool speed_valid;
    bool altitude_valid;
    uint32_t fix_updated_ms;
    // Same checksum-verified RMC epoch; independent of integer UI/VTG fields.
    bool velocity_valid;
    float speed_mps;
    float course_deg;
    float altitude_m; // GGA altitude in metres, preserving the fractional part
    
    float latitude;//维度
    float longitude;//经度

    int16_t heading;  // gps 航向
    int16_t speed;    // gps 速度
    int16_t altitude; // gps 高度

    int16_t speed_kont;    // gps 速度 单位  节
    int16_t altitude_feet; // gps 高度 单位  英尺

    int16_t air_press_height; // 气压 高度
    int16_t air_press_h_feet; // 气压 高度 单位  英尺

    int16_t gps_sat_num;    //可见的 gps 卫星数量
    int16_t beidou_sat_num; //可见的 beidou 卫星数量
    // China Standard Time (UTC+8), formatted as "YYYY-MM-DD HH:MM:SS".
    char utc_time[20];

    // QMI8658 internal temperature, in degrees Celsius.
    float mpu_temperature_c;
} gps_data_t;

#endif
