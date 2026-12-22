#pragma once
#include "host/ble_hs.h"
void elm_start(uint16_t conn,const char *name);
void elm_stop();
void elm_receive(const ble_gap_event *event);
