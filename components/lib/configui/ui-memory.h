#pragma once
// UI-only storage. Never used for DMA or while the flash cache is disabled.
#ifdef ESP_PLATFORM
#include "esp_attr.h"
#define UI_BSS EXT_RAM_BSS_ATTR
#else
#define UI_BSS
#endif
