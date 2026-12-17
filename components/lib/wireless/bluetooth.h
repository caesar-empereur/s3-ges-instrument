#pragma once

// 蓝牙功能开关：设为 0 时不会启动 NimBLE，不会创建 BLE 服务或广播。
#define WIRELESS_BLUETOOTH_ENABLED 0

// 启动一个用于手机测试的 BLE GATT 服务。
// 设备名：P4-C6-BLE；支持特征值读、写和通知。
bool bluetooth_init(void);
