#pragma once

#include <stdbool.h>

// 无线功能总开关：设为 0 时不会启动 Wi-Fi，也不会创建 Wi-Fi 任务。
#define WIRELESS_WIFI_ENABLED 0

// WiFi STA 配置
#define WIFI_STA_SSID     "kawayi"
#define WIFI_STA_PASSWORD "daidaide"

// WiFi 状态日志打印周期，单位为毫秒。
#define WIFI_STATUS_LOG_INTERVAL_MS 5000U

// 启动 WiFi Station。函数只负责启动连接流程，不会阻塞主线程。
bool wifi_station_init(void);

// 查询当前是否已经获取到 IP 地址。
bool wifi_station_is_connected(void);
