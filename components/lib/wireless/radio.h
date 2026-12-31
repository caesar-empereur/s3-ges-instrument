#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "i18n/i18n.h"
#ifdef __cplusplus
extern "C" {
#endif
enum { RADIO_MAX = 24 };
typedef struct {
    char name[40];
    int rssi;
    bool secure, unsupported;
    uint8_t address[7];
} radio_device_t;
enum { REMOTE_MAX=6 };
typedef struct {
    i18n_text_id_t status;
    int error, count;
    bool selected, ready, busy, paired;
    uint8_t peer[7], found[REMOTE_MAX][7];
    int8_t rssi[REMOTE_MAX];
} remote_state_t;
typedef struct {
    i18n_text_id_t status;
    bool enabled, busy, connected, scanning;
    uint8_t connected_address[7], obd_address[7];
    bool obd_saved, obd_save_failed;
    uint8_t wifi_reason;  // ESP-IDF disconnect reason, zero for local status
    char peer[40], ip[20], mac[18];
    int count;
    radio_device_t list[RADIO_MAX];
    remote_state_t remote;
} radio_state_t;
typedef enum { RADIO_ENABLE, RADIO_DISABLE, RADIO_SCAN, RADIO_JOIN, RADIO_DROP,
               RADIO_FORGET, RADIO_RETRY, REMOTE_JOIN, REMOTE_DROP, REMOTE_RETRY, REMOTE_DISCONNECT } radio_op_t;
void radio_read(bool ble, radio_state_t *out);
bool radio_submit(bool ble, radio_op_t op, const radio_device_t *device, const char *password);
#ifdef __cplusplus
}
#endif
