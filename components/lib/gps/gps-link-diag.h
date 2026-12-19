#ifndef GPS_LINK_DIAG_H
#define GPS_LINK_DIAG_H

/*
 * GPS 串口诊断接口（菜单 "GPS连接" 页面使用）。
 * GPS 串口由主循环的 gps_poll() 持续读取，
 * 读取时顺便把收到的原始行记录在环形缓冲里，这里只读快照，不访问串口。
 * 所有调用都在 Arduino loop 任务里（LVGL 定时器同一任务），不需要加锁。
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint32_t baud;
    bool ready, locked;
    int rx_pin;
    int tx_pin;
    uint32_t rx_bytes;     /* 上电以来收到的字节数 */
    uint32_t rx_lines;     /* 上电以来收到的行数（以换行结束） */
    uint32_t nmea_lines;   /* 其中以 $ 开头、被识别的 NMEA 语句数 */
    uint32_t last_rx_ms;   /* 最后一次收到字节的 millis()，0 表示从未收到 */
    uint32_t idle_ms;      /* 距最后一次收到字节多少毫秒（从未收到时为 0） */
    bool fix_valid;        /* RMC 状态为 A 且数据未超时 */
    char rmc_status;       /* 最近一条 RMC 的状态字段：'A' 有效 / 'V' 无效 / 0 未收到 */
    int16_t used_sat;      /* GGA 中参与定位的卫星数 */
    int16_t gps_vis_sat;   /* GPGSV 可见 GPS 卫星数 */
    int16_t beidou_vis_sat;/* BDGSV/GBGSV 可见北斗卫星数 */
    float latitude;
    float longitude;
} gps_link_status_t;

void gps_link_get_status(gps_link_status_t * status);

/*
 * 把最近收到的原始行（最旧在前、最新在后，以 '\n' 分隔）拷到 out，最多 max_lines 行。
 * 不可打印字符替换成 '.'，波特率不对时可以看到乱码。返回写入的字符数。
 */
size_t gps_link_get_recent_lines(char * out, size_t size, uint32_t max_lines);

#ifdef __cplusplus
}
#endif

#endif
