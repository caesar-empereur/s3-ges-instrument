#include <Arduino.h>
#include "recovery.h"
#include "resources.h"
#include "esp_app_desc.h"
#include <esp_heap_caps.h>
#include "wireless/wifi-station.h"
#include "wireless/bluetooth.h"
#include <lvgl.h>
#include "gyro/qmi.h"
#include "gps/zhongkewei-gps.h"
#include "gps/track-recorder.h"
#include "button/button.h"
#include "configui/config-save.h"
#include "configui/configlvgl.h"
#include "refresh/refresh-data.h"
#include "lvgl/lvgl-display-init.h"
#include "brand/brand-splash.h"
#include "font/app-font.h"
#include "i18n/i18n.h"
#include "audio/audio.h"
#include "BATTERY/battery-ui.h"
#include "BATTERY/battery-policy.h"
#include "gesture/attitude-alarm.h"
#include "gesture/compass-lvgl.h"
#include "speed/speed-ui.h"
static void system_up_bar_anim_cb(void * bar, int32_t value) {
    lv_bar_set_value(static_cast<lv_obj_t *>(bar), value, LV_ANIM_OFF);
}

// Set to true to restore the logo animation before the progress bar.
static constexpr bool SHOW_BRAND_SPLASH = false;

static constexpr int32_t PROGRESS_MAX = 1000;
static constexpr int32_t STARTUP_FIRST = 40;
static constexpr int32_t ASSETS_DONE = 650;
static constexpr int32_t SELF_CHECK = 740;

static void startup_progress(void *bar, unsigned done, unsigned total){
    system_up_bar_anim_cb(bar, STARTUP_FIRST + (ASSETS_DONE-STARTUP_FIRST)*done/total);
    // Flush synchronously without dispatching touch events during setup.
    lv_refr_now(nullptr);
}

static lv_obj_t *startup_screen(){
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
    lv_bar_set_value(system_up_bar, STARTUP_FIRST, LV_ANIM_OFF);
    lv_obj_set_style_radius(system_up_bar, LV_RADIUS_CIRCLE, LV_PART_MAIN);
    lv_obj_set_style_radius(system_up_bar, LV_RADIUS_CIRCLE, LV_PART_INDICATOR);
    lv_obj_set_style_border_width(system_up_bar, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(system_up_bar, 3, LV_PART_MAIN);
    lv_obj_set_style_bg_color(system_up_bar, lv_color_hex(0x123333), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(system_up_bar, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_bg_color(system_up_bar, lv_color_hex(0x00FFFF), LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(system_up_bar, LV_OPA_COVER, LV_PART_INDICATOR);

    lv_screen_load(system_up_screen);
    if (SHOW_BRAND_SPLASH) brand_splash_delete();
    lv_refr_now(NULL);
    return system_up_bar;
}

static void system_up_ui_lvgl(lv_obj_t *system_up_bar = startup_screen()){
    // Keep the IMU settling and spoken self-check window after the asset read.
    constexpr uint32_t PROGRESS_ANIM_DURATION_MS = 2200;
    lv_bar_set_value(system_up_bar, SELF_CHECK, LV_ANIM_OFF);
    lv_screen_load(lv_obj_get_screen(system_up_bar));
    lv_refr_now(nullptr);
    delay(80);

    lv_anim_t progress_anim;
    lv_anim_init(&progress_anim);
    lv_anim_set_var(&progress_anim, system_up_bar);
    lv_anim_set_values(&progress_anim, SELF_CHECK, PROGRESS_MAX);
    lv_anim_set_duration(&progress_anim, PROGRESS_ANIM_DURATION_MS);
    lv_anim_set_path_cb(&progress_anim, lv_anim_path_linear);
    lv_anim_set_exec_cb(&progress_anim, system_up_bar_anim_cb);
    lv_anim_start(&progress_anim);

#if APP_BEEPER_ENABLED
    battery_poll();
    bool checked=battery_get_status().external_power_known && qmi_read().attitude_status!=2 && audio_is_ready();
    ESP_LOGI("power","Startup sensor check=%d audio=%d",checked,audio_is_ready());
    if(config_save_get(CONFIG_SAVE_START_SOUND)) beeper_system(checked?VOICE_READY:VOICE_CHECK);
#endif
    uint32_t animation_start = millis();
    while(millis() - animation_start < PROGRESS_ANIM_DURATION_MS + 50){
        lv_timer_handler();
        delay(5);
    }
    lv_bar_set_value(system_up_bar, PROGRESS_MAX, LV_ANIM_OFF);
    lv_timer_handler();
    delay(150);
}




void setup() {
    using recovery::Stage;
    // LVGL allocates many small objects via libc. Keep internal SRAM available
    // for Wi-Fi/BT controller tasks and DMA buffers even after menu rebuilds.
    heap_caps_malloc_extmem_enable(0);
    recovery::begin();
    config_save_init();
    recovery::load_history();
    recovery::checkpoint(Stage::touch);
    if(!lvgl_touch_init(recovery::skip_touch())) recovery::touch_failed();
    recovery::checkpoint(Stage::display);
    lvgl_display_init();
    i18n_init((i18n_language_t)config_save_get(CONFIG_SAVE_LANGUAGE));
    if (SHOW_BRAND_SPLASH) brand_splash_show();
    lv_obj_t *boot_bar = startup_screen();
    ESP_LOGI("boot_ui","first frame displayed, loading resources");
    recovery::checkpoint(Stage::resources);
    resources_init(startup_progress, boot_bar);
    lv_bar_set_value(boot_bar, ASSETS_DONE, LV_ANIM_OFF);
    lv_refr_now(nullptr);
    // Reserve both large contiguous canvases before menus and map tiles
    // fragment PSRAM. Neither getter switches the active screen.
    speed_ui_get_canvas();
    compass_lvgl_get_canvas();
    recovery::checkpoint(Stage::sensors);
    battery_init();
    battery_ui_init();
    qmi_start();
    recovery::checkpoint(Stage::audio);
    audio_init();
    configlvgl_ui_init();
#if APP_BEEPER_ENABLED
    if(config_save_get(CONFIG_SAVE_START_SOUND)) beeper_system(VOICE_START);
#endif
    recovery::checkpoint(Stage::selftest);
    system_up_ui_lvgl(boot_bar);
    ESP_LOGI("boot_ui","self-check finished");
    recovery::checkpoint(Stage::radio);
    show_gesture();
    button_init();
    // GPS uses the board RX/TX pads independently of native USB.
    gps_start();
    track_recorder_init();
    wifi_station_restore();
    ble_restore();
    recovery::start_export();
    char build_id[17];
    esp_app_get_elf_sha256(build_id, sizeof build_id);
    ESP_LOGI("update", "S3GES_READY %s %s", build_id,
             !resource_atlas() || !resource_voices() ? "ERROR" :
             "ASSETS");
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
    static battery_plug_t plug{};
    static bool showing_plug;
    auto battery = battery_get_status();
    uint32_t now = millis();
    bool show = battery_plug_step(&plug, &battery, now, critical || held);
    if(show != showing_plug) {
        showing_plug = show;
#if APP_BEEPER_ENABLED
        if(show && config_save_get(CONFIG_SAVE_PLUG_SOUND))
            beeper_system(battery.charging?VOICE_CHARGE:VOICE_POWER);
#endif
        ESP_LOGI("power", "Plug overlay %s VBUS=%d battery=%d SOC=%u charging=%d",
                 show ? "on" : "off", plug.plugged, battery.state,
                 (unsigned)battery.percent, battery.charging);
    }
#if APP_BEEPER_ENABLED
    if(!plug.plugged) beeper_cancel_power(false);
    if(active && !critical && !held) beeper_cancel_power(true);
#endif
    battery_ui_plug_tick(show, now-plug.start_ms);
    if(!critical && !held) {
        if(active) display_power_animation(false, 0);
        active = automatic = false;
        return false;
    }
    if(!active || critical != automatic) {
        active = true;
        started = millis();
        duration = critical ? 1450 : battery_power_key_duration_ms();
#if APP_BEEPER_ENABLED
        beeper_page(0,{},VOICE_NONE,true);
        if(config_save_get(CONFIG_SAVE_OFF_SOUND)) beeper_system(VOICE_OFF);
#endif
    }
    automatic = critical;
    const uint32_t elapsed = critical ? millis() - started : pressed;
    const uint16_t degrees = elapsed >= duration ? 360 : elapsed * 360 / duration;
    display_power_animation(true, degrees);
    if(critical && elapsed >= duration) {
        battery_shutdown_if_critical();
        delay(100);
    }
    delay(24);
    return true;
}

void loop() {
    using recovery::Stage;
    recovery::heartbeat(ges_show_type);
    gps_poll();
    battery_poll();
    // Keep the snapshots stable. The key sampler continues queuing presses.
    recovery::stage(Stage::slide);
    if(page_slide_tick()) return;
    recovery::stage(Stage::power);
    if(power_animation_tick()) return;
    recovery::stage(Stage::buttons);
    button_poll();
    recovery::stage(Stage::ui);
    lvgl_check_touch();
}
