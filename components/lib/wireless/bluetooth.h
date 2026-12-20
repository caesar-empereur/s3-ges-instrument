#pragma once
#include "radio.h"
void ble_command(radio_op_t op, const radio_device_t &device);
void ble_snapshot(radio_state_t *out);
void ble_restore();
void ble_tick();
void ble_obd_verified();
