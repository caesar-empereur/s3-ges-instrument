include("${CMAKE_CURRENT_LIST_DIR}/font/app-font-sources.cmake")

idf_component_register(

    SRCS 
    ${APP_FONT_SRCS}
    "font/inclinometer-digits-72.c"
    "font/gps-digits-104.c"
    "font/gps-digits-124.c"
    "font/elevation-digits.c"
    "font/gps-digits-88.c"

    "button/button.cpp"

    "BATTERY/battery-ui.c"
    "brand/brand-splash.cpp"
    "brand/brand-logo-images.c"
    "i18n/i18n.c"
    "i18n/i18n-generated.c"
    "configui/configlvgl.c"
    "configui/config-save.c"
    "configui/sd-browser-ui.c"
    "configui/radio-ui.c"


    "gesture/compass-lvgl.c"
    "gesture/gesture-lvgl.c"
    "gesture/attitude-alarm.c"
    "gesture/gesture-fps.c"
    "gesture/horizon-draw-lvgl.c"
    "speed/speed-ui.cpp"
    "wireless/elm.cpp"
    "gps/zhongkewei-gps.cpp"
    "gps/gps-ui-lvgl.cpp"
    "gps/track-recorder.cpp"
    "map/map-sd.cpp"
    "map/sd-browser.cpp"
    "map/map-ui.cpp"
    "map/map-font-16.c"
    "map/osm-tiles.cpp"
    "radar/radar-ui.cpp"
    "radar/radar-feed.cpp"
    "radar/radar-data.cpp"

    "lvgl/lvgl-display-init.cpp"
    "lvgl/fps-monitor.c"


    "refresh/refresh-data.cpp"


    "BATTERY/battery.c"
    "audio/beeper.c"
    "resources.c"

    "wireless/wifi-station.cpp"
    "wireless/bluetooth.cpp"


    "gyro/qmi.cpp"
    INCLUDE_DIRS "."
    PRIV_REQUIRES esp_rom esp_partition
    REQUIRES waveshare__esp32_s3_touch_amoled_2_16 esp_lcd_touch 
	arduino-esp32 
	lvgl
	esp_lcd
	esp_adc
	esp_driver_gpio
    esp_driver_uart
	esp_driver_i2c
	esp_driver_i2s
	esp_driver_ledc
	esp_mm
	fatfs
	nvs_flash
	esp_wifi
	esp_netif
    esp_http_client
    json
    mbedtls
    espressif__libpng
    lwip
	esp_event
	bt
)


set(pack_dir "${CMAKE_CURRENT_BINARY_DIR}/instrument")
set(pack_header "${pack_dir}/resource_sizes.h")
add_custom_command(OUTPUT "${pack_header}" "${pack_dir}/fs/dash.rle" "${pack_dir}/fs/voices.bin" "${pack_dir}/assets.bin"
    COMMAND "${PYTHON}" "${CMAKE_CURRENT_SOURCE_DIR}/pack_resources.py" "${pack_dir}"
    DEPENDS pack_resources.py speed/dash.bin audio/voices.bin
    VERBATIM)
add_custom_target(instrument_assets DEPENDS "${pack_header}" "${pack_dir}/fs/dash.rle" "${pack_dir}/fs/voices.bin" "${pack_dir}/assets.bin")
add_dependencies(${COMPONENT_LIB} instrument_assets)
target_include_directories(${COMPONENT_LIB} PRIVATE "${pack_dir}")
esptool_py_flash_to_partition(flash "assets" "${pack_dir}/assets.bin")
add_dependencies(flash instrument_assets)
