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

# The generated ELF placeholder inherits every component include directory.
# Keep its compiler command within the Windows CreateProcess limit.
if(CMAKE_HOST_WIN32)
    set(CMAKE_NINJA_FORCE_RESPONSE_FILE ON)
endif()

