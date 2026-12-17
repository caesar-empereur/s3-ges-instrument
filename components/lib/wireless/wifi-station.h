#pragma once
#include "radio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

// Hold only for state copies. Never call a stack API under this lock.
struct RadioState {
    StaticSemaphore_t storage;
    SemaphoreHandle_t mutex = xSemaphoreCreateMutexStatic(&storage);
    radio_state_t data{};
    RadioState(){ data.status=I18N_RAD_OFF; }
    template<typename Fn> void edit(Fn fn) {
        xSemaphoreTake(mutex, portMAX_DELAY);
        fn(data);
        xSemaphoreGive(mutex);
    }
    void read(radio_state_t *out) {edit([&](auto &s){ *out=s; });}
};

bool wifi_station_has_ip();
void wifi_station_restore();
