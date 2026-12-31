#pragma once
#ifndef __ASSEMBLER__
#include <stdint.h>
#include <stdlib.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <stdbool.h>
typedef int esp_err_t,nvs_handle_t;
typedef void *TaskHandle_t,*SemaphoreHandle_t,*QueueHandle_t;
#define ESP_OK 0
#define ESP_FAIL -1
#define ESP_LOGI(...)
#define ESP_LOGW(...)
#define ESP_LOGE(...)
#define ESP_LOGD(...)
#define IRAM_ATTR
#define DRAM_ATTR
#define esp_err_to_name(code) ((code)==ESP_OK?"ESP_OK":"ESP_FAIL")
#define heap_caps_malloc(n,...) malloc(n)
#define heap_caps_calloc(n,s,...) calloc(n,s)
#define heap_caps_free free
#define heap_caps_realloc(p,n,...) realloc(p,n)
#define heap_caps_get_total_size(c) ((c)==1?8388608:327680)
#define heap_caps_get_free_size(c) ((c)==1?5032140:95536)
#define MALLOC_CAP_SPIRAM 1
#define MALLOC_CAP_INTERNAL 2
#define MALLOC_CAP_8BIT 0
#define nvs_open(...) -1
#define nvs_commit(...) 0
#define nvs_close(...)
#define nvs_set_blob(...) 0
#define nvs_get_blob(...) -1
#define esp_timer_get_time() (3723000000LL+lv_tick_get()*1000LL)
#define millis() (10000+lv_tick_get())
#define delay(n) lv_tick_inc(n)
#define pdTRUE 1
#define pdPASS 1
#define xTaskCreatePinnedToCore(...) 0
#define xTaskCreatePinnedToCoreWithCaps(...) 0
#define xQueueCreateWithCaps(...) NULL
#define xQueueSend(...) 0
#define xQueueReceive(...) 0
#define xSemaphoreCreateBinary() NULL
#define xSemaphoreGive(...)
#define xSemaphoreTake(...)
#define ulTaskNotifyTake(...)
#define xTaskNotifyGive(...)
#define xTaskGetCurrentTaskHandle() NULL
#define xTaskGetIdleTaskHandleForCore(i) NULL
#define esp_register_freertos_tick_hook_for_cpu(...) 0
#define esp_deregister_freertos_tick_hook_for_cpu(...)
#endif
