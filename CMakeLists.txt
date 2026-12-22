# For more information about build system see
# https://docs.espressif.com/projects/esp-idf/en/latest/api-guides/build-system.html
# The following five lines of boilerplate have to be in your project's
# CMakeLists in this exact order for cmake to work correctly
cmake_minimum_required(VERSION 3.16)

# 关闭组件管理器的"新版本检查"。该检查会按注册表最新版本重新求解依赖，
# esp_hosted 2.13+ 的依赖里带有本工程不存在的 Kconfig 条件
# (ESP_HOSTED_HOST_USB_*_MANIFEST)，会导致 "Missing required kconfig option after retry"。
# 不影响 dependencies.lock 中锁定的版本；需要升级依赖时手动运行 idf.py update-dependencies。
set(ENV{IDF_COMPONENT_CHECK_NEW_VERSION} 0)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
# "Trim" the build. Include the minimal set of components, main, and anything it depends on.
add_compile_options(-Wno-format)
add_compile_options(-Wno-ignored-qualifiers)
add_compile_options(-Wno-attributes)
add_compile_options(-Wno-unused-function)
add_compile_options(-Wno-narrowing)
add_compile_options(-Wno-maybe-uninitialized)
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -Wno-overloaded-virtual")
project(s3-ges-instrument)

# Keep the CO5300 dark until the application has cleared its display RAM.
# Patch only the build copy of the Waveshare BSP, never the managed package.
idf_component_get_property(amoled_bsp waveshare__esp32_s3_touch_amoled_2_16 COMPONENT_LIB)
idf_component_get_property(amoled_dir waveshare__esp32_s3_touch_amoled_2_16 COMPONENT_DIR)
set(bsp_source "${amoled_dir}/esp32_s3_touch_amoled_2_16.c")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${bsp_source}")
file(READ "${bsp_source}" bsp_code)
function(replace_panel_init original replacement)
    string(FIND "${bsp_code}" "${original}" pos)
    if(pos EQUAL -1)
        message(FATAL_ERROR "Waveshare panel init changed. Review the black-screen startup sequence.")
    endif()
    string(REPLACE "${original}" "${replacement}" updated "${bsp_code}")
    set(bsp_code "${updated}" PARENT_SCOPE)
endfunction()
replace_panel_init("{0x51, (uint8_t[]){0xFF}, 1, 0}," "{0x51, (uint8_t[]){0x00}, 1, 0},")
replace_panel_init("{0x29, (uint8_t[]){0x00}, 0, 600}," "")
replace_panel_init("esp_lcd_panel_disp_on_off(panel_handle, true);" "")
set(dark_bsp "${CMAKE_BINARY_DIR}/amoled_dark_boot.c")
file(CONFIGURE OUTPUT "${dark_bsp}" CONTENT "${bsp_code}" @ONLY)
get_target_property(bsp_sources ${amoled_bsp} SOURCES)
list(FILTER bsp_sources EXCLUDE REGEX "esp32_s3_touch_amoled_2_16[.]c$")
set_property(TARGET ${amoled_bsp} PROPERTY SOURCES ${bsp_sources} "${dark_bsp}")

# The generated ELF placeholder inherits every component include directory.
# Keep its compiler command within the Windows CreateProcess limit.
if(CMAKE_HOST_WIN32)
    set(CMAKE_NINJA_FORCE_RESPONSE_FILE ON)
endif()

