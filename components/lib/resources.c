#include "resources.h"
#include "resource_sizes.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_rom_crc.h"
#include "esp_spiffs.h"
#include <stdio.h>

static const unsigned offsets[] = BG_OFFSETS;
static const uint8_t *dash, *voices;

// Read once before starting the radio and audio tasks. Never allocate in internal
// RAM as a fallback, never format an incompatible or damaged partition.
static uint8_t *load(const char *path, unsigned size, uint32_t crc)
{
    FILE *file = fopen(path, "rb");
    uint8_t *data = file ? heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) : NULL;
    if (!data || fread(data, 1, size, file) != size || fgetc(file) != EOF ||
        ferror(file) || esp_rom_crc32_le(0, data, size) != crc) {
        ESP_LOGE("assets", "Cannot load %s. Flash matching SPIFFS image", path);
        heap_caps_free(data);
        data = NULL;
    }
    if (file) fclose(file);
    return data;
}

void resources_init(void)
{
    const esp_vfs_spiffs_conf_t cfg = {
        .base_path = "/assets", .partition_label = "spiffs",
        .max_files = 1, .format_if_mount_failed = false
    };
    esp_err_t rc = esp_vfs_spiffs_register(&cfg);
    if (rc != ESP_OK) {
        ESP_LOGE("assets", "SPIFFS mount failed: %s", esp_err_to_name(rc));
        return;
    }
    dash = load("/assets/dash.rle", DASH_SIZE, DASH_CRC);
    voices = load("/assets/voices.bin", VOICE_SIZE, VOICE_CRC);
    esp_vfs_spiffs_unregister(cfg.partition_label);
    ESP_LOGI("assets", "dash=%u voice=%u PSRAM free=%u", dash ? DASH_SIZE : 0,
             voices ? VOICE_SIZE : 0, (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
}

const uint8_t *resource_atlas(void) { return dash ? dash + offsets[7] : NULL; }
const uint8_t *resource_voices(void) { return voices; }
unsigned resource_voice_size(void) { return voices ? VOICE_SIZE : 0; }

bool resource_background(unsigned index, uint16_t *pixels)
{
    if (!dash || !pixels || index >= 7) return false;
    const uint16_t *run = (const uint16_t *)(dash + offsets[index]);
    const uint16_t *end = (const uint16_t *)(dash + offsets[index + 1]);
    unsigned remaining = 480 * 480;
    while (run < end) {
        unsigned count = *run++;
        uint16_t color = *run++;
        if (!count || count > remaining) return false;
        remaining -= count;
        while (count--) *pixels++ = color;
    }
    return remaining == 0;
}
