#include "button.h"

#include <Arduino.h>
#include <stdint.h>
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "lvgl.h"
#include "../audio/audio.h"
#include "../configui/configlvgl.h"
#include "../configui/global_config.h"
#include "../pins/pin-config.h"
#include "../refresh/refresh-data.h"
#include "../speed/speed-ui.h"

#if ACTIVE_SCREEN_TYPE == SCREEN_TYPE_HUAXIACAI_480_480

#define BUTTON_DEBOUNCE_MS 220
#define BUTTON_QUEUE_LEN 8

#if BUTTON_MENU_SCROLL_REVERSED != 0 && BUTTON_MENU_SCROLL_REVERSED != 1
#error "BUTTON_MENU_SCROLL_REVERSED must be 0 or 1"
#endif

typedef enum {
    BUTTON_EVENT_CONFIRM = 0,
    BUTTON_EVENT_CONFIRM_LONG,
    BUTTON_EVENT_NEXT,
    BUTTON_EVENT_PREV,
    BUTTON_EVENT_RETURN,
    BUTTON_EVENT_COUNT
} button_event_t;

typedef struct {
    uint8_t event;
} button_queue_item_t;

static QueueHandle_t button_queue;
static uint32_t last_button_ms[BUTTON_EVENT_COUNT];

static void IRAM_ATTR send_button_from_isr(button_event_t event)
{
    if(button_queue == NULL) {
        return;
    }

    button_queue_item_t item = {
        .event = (uint8_t)event,
    };
    BaseType_t higher_priority_task_woken = pdFALSE;
    xQueueSendFromISR(button_queue, &item, &higher_priority_task_woken);
    if(higher_priority_task_woken == pdTRUE) {
        portYIELD_FROM_ISR();
    }
}

static void IRAM_ATTR next_button_isr()
{
    send_button_from_isr(BUTTON_EVENT_NEXT);
}

static void IRAM_ATTR prev_button_isr()
{
    send_button_from_isr(BUTTON_EVENT_PREV);
}

static void IRAM_ATTR return_button_isr()
{
    send_button_from_isr(BUTTON_EVENT_RETURN);
}

static void switch_gfx_next(void)
{
    ges_show_type = gfx_next_screen_type(ges_show_type);
}

static void switch_gfx_prev(void)
{
    ges_show_type = gfx_prev_screen_type(ges_show_type);
}

static void handle_button_on_lvgl(void * user_data)
{
    button_event_t event = (button_event_t)(intptr_t)user_data;

    if(ges_show_type >= 1 && ges_show_type <= GFX_SWITCH_SCREENS) {
        if(event == BUTTON_EVENT_NEXT) {
            switch_gfx_next();
            audio_beep_play();
            update_gfx_screen();
        }
        else if(event == BUTTON_EVENT_PREV) {
            switch_gfx_prev();
            audio_beep_play();
            update_gfx_screen();
        }
        else if(event == BUTTON_EVENT_RETURN) {
            audio_beep_play();
            return_to_lvgl();
        }
        return;
    }

    if(event == BUTTON_EVENT_NEXT) {
#if BUTTON_MENU_SCROLL_REVERSED
        configlvgl_button_prev();
#else
        configlvgl_button_next();
#endif
    }
    else if(event == BUTTON_EVENT_PREV) {
#if BUTTON_MENU_SCROLL_REVERSED
        configlvgl_button_next();
#else
        configlvgl_button_prev();
#endif
    }
    else if(event == BUTTON_EVENT_CONFIRM) {
        configlvgl_button_confirm();
    }
    else if(event == BUTTON_EVENT_CONFIRM_LONG) {
        configlvgl_button_confirm_long();
    }
    else if(event == BUTTON_EVENT_RETURN) {
        configlvgl_button_return();
    }
}

static void button_task(void * parameter)
{
    (void)parameter;

    button_queue_item_t item;
    bool last_raw=false, pressed=false, long_sent=false;
    uint32_t changed_ms=millis(), pressed_ms=0;
    for(;;) {
        uint32_t poll_ms=millis();
        bool raw=digitalRead(CONFIRM_BUTTON)==LOW;
        if(raw!=last_raw) { last_raw=raw; changed_ms=poll_ms; }
        if(poll_ms-changed_ms>=30 && raw!=pressed) {
            pressed=raw;
            if(pressed) { pressed_ms=poll_ms; long_sent=false; }
            else if(!long_sent) {
                lv_async_call(handle_button_on_lvgl,(void *)(intptr_t)BUTTON_EVENT_CONFIRM);
            }
        }
        if(pressed && raw && !long_sent && poll_ms-pressed_ms>=1000) {
            long_sent=true;
            lv_async_call(handle_button_on_lvgl,(void *)(intptr_t)BUTTON_EVENT_CONFIRM_LONG);
        }
        if(xQueueReceive(button_queue, &item, pdMS_TO_TICKS(20)) != pdTRUE) {
            continue;
        }

        if(item.event >= BUTTON_EVENT_COUNT) {
            continue;
        }

        uint32_t now = millis();
        if(now - last_button_ms[item.event] < BUTTON_DEBOUNCE_MS) {
            continue;
        }
        last_button_ms[item.event] = now;

        lv_async_call(handle_button_on_lvgl, (void *)(intptr_t)item.event);
    }
}

void button_init(void)
{
    if(button_queue != NULL) {
        return;
    }

    button_queue = xQueueCreate(BUTTON_QUEUE_LEN, sizeof(button_queue_item_t));
    if(button_queue == NULL) {
        return;
    }

    pinMode(CONFIRM_BUTTON, INPUT_PULLUP);
    pinMode(RIGHT_DOWN_BUTTON, INPUT_PULLUP);
    pinMode(LEFT_UP_BUTTON, INPUT_PULLUP);
    pinMode(RETURN_BUTTON, INPUT_PULLUP);

    attachInterrupt(digitalPinToInterrupt(RIGHT_DOWN_BUTTON), next_button_isr, FALLING);
    attachInterrupt(digitalPinToInterrupt(LEFT_UP_BUTTON), prev_button_isr, FALLING);
    attachInterrupt(digitalPinToInterrupt(RETURN_BUTTON), return_button_isr, FALLING);

    xTaskCreate(button_task, "button_task", 3072, NULL, 2, NULL);
}

#elif ACTIVE_SCREEN_TYPE == SCREEN_TYPE_WAVESHARE_S3
#include "button-input.h"
#include "../wireless/bluetooth.h"
#include "../wireless/muzhten.h"
#include <atomic>
static std::atomic<uint32_t> held_ms{0};
uint32_t power_held_ms(void) { return held_ms.load(); }
#include "driver/gpio.h"
#include "../lvgl/lvgl-display-init.h"

using board_keys::Action;
static QueueHandle_t actions;

static void sample_buttons(void*) {
    board_keys::Contact boot, key;
    board_keys::Power power;
    muzhten::Buttons handset;
    // Ignore a key already held at startup until it is released.
    boot.raw=boot.down=!gpio_get_level(PIN_BUTTON_BOOT);
    key.raw=key.down=!gpio_get_level(PIN_BUTTON_KEY);
    bool armed=!gpio_get_level(PIN_BUTTON_POWER);
    TickType_t tick=xTaskGetTickCount();
    for(;;) {
        uint32_t now=millis();
        bool high=gpio_get_level(PIN_BUTTON_POWER);
        if(!armed && !high) armed=true;
        Action action=armed ? power.sample(high,now) : Action::none;
        held_ms.store(power.held_ms(now));
        if(action!=Action::none) xQueueSend(actions,&action,0);
        action=handset.sample(muzhten::take(),now);
        if(action!=Action::none) xQueueSend(actions,&action,0);
        if(boot.update(!gpio_get_level(PIN_BUTTON_BOOT),now) && boot.down) {
            action=Action::left;
            xQueueSend(actions,&action,0);
        }
        if(key.update(!gpio_get_level(PIN_BUTTON_KEY),now) && key.down) {
            action=Action::right;
            xQueueSend(actions,&action,0);
        }
        vTaskDelayUntil(&tick,pdMS_TO_TICKS(5));
    }
}

void button_init(void) {
    if(actions) return;
    gpio_config_t cfg={};
    cfg.pin_bit_mask=(1ULL<<PIN_BUTTON_BOOT)|(1ULL<<PIN_BUTTON_KEY)|(1ULL<<PIN_BUTTON_POWER);
    cfg.mode=GPIO_MODE_INPUT; // external 10k pull-ups, never drive the PMIC
    ESP_ERROR_CHECK(gpio_config(&cfg));
    ESP_LOGI("keys","idle BOOT=%d KEY=%d SYS_OUT=%d",gpio_get_level(PIN_BUTTON_BOOT),
             gpio_get_level(PIN_BUTTON_KEY),gpio_get_level(PIN_BUTTON_POWER));
    actions=xQueueCreate(12,sizeof(Action));
    if(!actions || xTaskCreatePinnedToCore(sample_buttons,"keys",2560,nullptr,3,nullptr,0)!=pdPASS) {
        if(actions) vQueueDelete(actions);
        actions=nullptr;
        ESP_LOGE("keys","button sampler unavailable");
    }
}

void button_poll(void) {
    // Only the UI thread may change screens, play feedback or call LVGL.
    int page=ges_show_type;
    using dashboard::Choice;
    const bool remote=ble_take_page_press();
    Action action;
    if(remote){
        if(!page || speed_theme_action(page,Choice::consume)) return;
        action=Action::left;
    }else if(!actions || xQueueReceive(actions,&action,0)!=pdTRUE) return;
    if(instrument_drawer_open()){
        instrument_drawer_close();
        lvgl_ignore_gfx_gesture_until_release();
        return;
    }
    Choice op=action==Action::left?Choice::up:action==Action::right?Choice::down:
              action==Action::confirm?Choice::accept:action==Action::back?Choice::cancel:Choice::none;
    if(action==Action::back && (page==2 || dashboard::Themes::slot(page)>=0) && !speed_theme_action(page,Choice::consume))
        op=Choice::open;
    if(speed_theme_action(page,op)){
        lvgl_ignore_gfx_gesture_until_release();
        audio_beep_play();
        return;
    }
    if(page) {
        if(action==Action::left || action==Action::right) {
            lvgl_ignore_gfx_gesture_until_release();
            ges_show_type=action==Action::left ? gfx_next_screen_type(page) : gfx_prev_screen_type(page);
            audio_beep_play();
            update_gfx_screen();
        } else if(action==Action::confirm) {
            audio_beep_play();
            return_to_lvgl();
        }
    } else {
        switch(action) {
            case Action::left: configlvgl_button_prev(); break;
            case Action::right: configlvgl_button_next(); break;
            case Action::confirm: configlvgl_button_confirm(); break;
            case Action::back: configlvgl_button_return(); break;
            default: break;
        }
    }
    const char *name=remote?"YK20":action==Action::left?"BOOT":action==Action::right?"KEY":
                     action==Action::back?"POWER double":"POWER single";
    ESP_LOGI("keys","%s page=%d -> %d",name,page,ges_show_type);
}
#else

void button_init(void)
{
}

#endif

#if ACTIVE_SCREEN_TYPE != SCREEN_TYPE_WAVESHARE_S3
void button_poll(void) {}
#endif
