#include "resources.h"
#include "resource_sizes.h"
#include "esp_log.h"
#include "esp_rom_crc.h"
#include "esp_heap_caps.h"
#include "esp_partition.h"

static const unsigned offsets[] = BG_OFFSETS;
enum { BACKGROUNDS = sizeof offsets / sizeof offsets[0] - 1 };
static const uint8_t *dash, *voices;

void resources_init(resource_progress_t progress, void *ctx)
{
    const esp_partition_t *part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, 0x40, "assets");
    const unsigned total = DASH_SIZE + VOICE_SIZE;
    if (!part || part->encrypted || total > part->size) {
        ESP_LOGE("assets", "Missing or incompatible resource partition");
        return;
    }
    uint8_t *data = heap_caps_malloc(total, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!data) {
        ESP_LOGE("assets", "Insufficient PSRAM");
        return;
    }
    for (unsigned pos = 0; pos < total;) {
        unsigned n = total - pos < 32768 ? total - pos : 32768;
        if (esp_partition_read(part, pos, data + pos, n) != ESP_OK) {
            ESP_LOGE("assets", "Read failed at %u", pos);
            heap_caps_free(data);
            return;
        }
        pos += n;
        if (progress) progress(ctx, pos, total);
    }
    // Independent checks keep a bad audio block from disabling the dials.
    const uint32_t dc = esp_rom_crc32_le(0, data, DASH_SIZE);
    const uint32_t vc = esp_rom_crc32_le(0, data + DASH_SIZE, VOICE_SIZE);
    if (dc != DASH_CRC)
        ESP_LOGE("assets", "Dashboard CRC failed: %08x expected %08x", (unsigned)dc, DASH_CRC);
    if (vc != VOICE_CRC)
        ESP_LOGE("assets", "Voice CRC failed: %08x expected %08x", (unsigned)vc, VOICE_CRC);
    dash = dc == DASH_CRC ? data : NULL;
    voices = vc == VOICE_CRC ? data + DASH_SIZE : NULL;
    if (!dash && !voices) heap_caps_free(data);
}
const uint8_t *resource_atlas(void) { return dash ? dash + offsets[BACKGROUNDS] : NULL; }
const uint8_t *resource_voices(void) { return voices; }
unsigned resource_voice_size(void) { return voices ? VOICE_SIZE : 0; }

bool resource_background(unsigned index, uint16_t *pixels)
{
    if (!dash || !pixels || index >= BACKGROUNDS) return false;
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
