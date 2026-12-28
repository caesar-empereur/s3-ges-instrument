idf_component_register(SRCS main.cpp recovery.cpp INCLUDE_DIRS "." REQUIRES lib)
target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=esp_panic_handler")
