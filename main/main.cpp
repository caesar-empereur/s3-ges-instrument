#include <Arduino.h>
#include <esp_heap_caps.h>
#include "wireless/wifi-station.h"
#include "wireless/bluetooth.h"
#include <lvgl.h>
#include "gyro/qmi.h"
#include "gps/zhongkewei-gps.h"
#include "gps/track-recorder.h"
#include "button/button.h"
#include "gyro/flight-recorder.h"
#include "configui/config-save.h"
#include "configui/configlvgl.h"
#include "refresh/refresh-data.h"
#include "lvgl/lvgl-display-init.h"
#include "brand/brand-splash.h"
#include "font/app-font.h"
#include "i18n/i18n.h"
#include "audio/audio.h"
#include "BATTERY/battery-ui.h"
#include "gesture/attitude-alarm.h"
static void system_up_bar_anim_cb(void * bar, int32_t value) {
    lv_bar_set_value(static_cast<lv_obj_t *>(bar), value, LV_ANIM_OFF);
}


void system_up_ui_lvgl(){
    constexpr int32_t PROGRESS_MAX = 1000;
    constexpr uint32_t PROGRESS_ANIM_DURATION_MS = 2200;

    lv_obj_t * system_up_screen = lv_obj_create(NULL);
    lv_obj_remove_flag(system_up_screen, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(system_up_screen, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(system_up_screen, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(system_up_screen, 0, 0);
    lv_obj_set_style_pad_all(system_up_screen, 0, 0);

    lv_obj_t * system_up_label = lv_label_create(system_up_screen);
    lv_label_set_text(system_up_label, i18n_get(I18N_SYSTEM_INITIALIZING));
    lv_obj_set_style_text_font(system_up_label, &app_font_22, 0);
    lv_obj_set_style_text_color(system_up_label, lv_color_hex(0x00FFFF), 0);
    lv_obj_align(system_up_label, LV_ALIGN_CENTER, 0, -35);

    lv_obj_t * system_up_bar = lv_bar_create(system_up_screen);
    lv_obj_set_size(system_up_bar, lv_pct(75), lv_pct(10));
    lv_obj_align(system_up_bar, LV_ALIGN_CENTER, 0, 30);
    lv_bar_set_range(system_up_bar, 0, PROGRESS_MAX);
    lv_bar_set_value(system_up_bar, 0, LV_ANIM_OFF);
    lv_obj_set_style_radius(system_up_bar, LV_RADIUS_CIRCLE, LV_PART_MAIN);
    lv_obj_set_style_radius(system_up_bar, LV_RADIUS_CIRCLE, LV_PART_INDICATOR);
    lv_obj_set_style_border_width(system_up_bar, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(system_up_bar, 3, LV_PART_MAIN);
    lv_obj_set_style_bg_color(system_up_bar, lv_color_hex(0x123333), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(system_up_bar, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_bg_color(system_up_bar, lv_color_hex(0x00FFFF), LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(system_up_bar, LV_OPA_COVER, LV_PART_INDICATOR);

    lv_screen_load(system_up_screen);
    brand_splash_delete();
    lv_refr_now(NULL);
    delay(80);

    lv_anim_t progress_anim;
    lv_anim_init(&progress_anim);
    lv_anim_set_var(&progress_anim, system_up_bar);
    lv_anim_set_values(&progress_anim, 0, PROGRESS_MAX);
    lv_anim_set_duration(&progress_anim, PROGRESS_ANIM_DURATION_MS);
    lv_anim_set_path_cb(&progress_anim, lv_anim_path_linear);
    lv_anim_set_exec_cb(&progress_anim, system_up_bar_anim_cb);
    lv_anim_start(&progress_anim);

    uint32_t animation_start = millis();
    while(millis() - animation_start < PROGRESS_ANIM_DURATION_MS + 50){
        lv_timer_handler();
        delay(5);
    }
    lv_bar_set_value(system_up_bar, PROGRESS_MAX, LV_ANIM_OFF);
    lv_timer_handler();
    delay(150);
#if APP_BEEPER_ENABLED
    beeper_play_startup();
#endif
}




void setup() {
    // LVGL allocates many small objects via libc. Keep internal SRAM available
    // for Wi-Fi/BT controller tasks and DMA buffers even after menu rebuilds.
    heap_caps_malloc_extmem_enable(0);
    config_save_init();
    lvgl_display_init();
    battery_init();
    battery_ui_init();
    flight_recorder_init();
    qmi_start();
    audio_init();
    attitude_alarm_init();
    configlvgl_ui_init();
    brand_splash_show();
    system_up_ui_lvgl();
    show_gesture();
    button_init();
    // Keep GPIO19/20 available for native USB Serial/JTAG during OBD testing.
    // gps_start();
    track_recorder_init();
    wifi_station_restore();
    ble_restore();
}
// The physical key remains under AXP2101 control. Releasing it before
// hardware power-off cancels the preview without a software shutdown.
static bool power_animation_tick() {
    static bool active, automatic;
    static uint32_t started;
    const bool critical = battery_shutdown_due();
    static uint32_t duration;
    const uint32_t pressed = power_held_ms();
    const bool held = pressed >= 800;
    if(!critical && !held) {
        if(active) display_power_animation(false, 0);
        active = automatic = false;
        return false;
    }
    if(!active || critical != automatic) {
        active = true;
        started = millis();
        duration = critical ? 1450 : battery_power_key_duration_ms();
        if(critical) flight_recorder_stop();
    }
    automatic = critical;
    const uint32_t elapsed = critical ? millis() - started : pressed;
    const uint16_t degrees = elapsed >= duration ? 360 : elapsed * 360 / duration;
    display_power_animation(true, degrees);
    if(critical && elapsed >= duration && (!flight_recorder_status().stopping || elapsed >= 2450)) {
        battery_shutdown_if_critical();
        delay(100);
    }
    delay(24);
    return true;
}

void loop() {
    // gps_poll();
    battery_poll();
    // Keep the snapshots stable. The key sampler continues queuing presses.
    if(page_slide_tick()) return;
    if(power_animation_tick()) return;
    button_poll();
    lvgl_check_touch();
}
