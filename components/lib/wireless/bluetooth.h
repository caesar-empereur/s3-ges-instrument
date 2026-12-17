#pragma once
#include "radio.h"
void ble_command(radio_op_t op, const radio_device_t &device);
void ble_snapshot(radio_state_t *out);
