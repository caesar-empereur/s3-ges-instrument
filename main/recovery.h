#pragma once
#include <stdint.h>

namespace recovery {
enum class Stage : uint32_t {
    config, touch, display, resources, sensors, audio, selftest, radio,
    inputs, slide, power, buttons, ui, diagnostic
};
void begin();
void checkpoint(Stage stage);
void load_history();
bool skip_touch();
void touch_failed();
void start_export();
void heartbeat(int page);
void stage(Stage stage);
}
