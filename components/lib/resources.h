#pragma once
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void resources_init(void);
const uint8_t *resource_atlas(void);
const uint8_t *resource_voices(void);
unsigned resource_voice_size(void);
bool resource_background(unsigned index, uint16_t *pixels);

#ifdef __cplusplus
}
#endif
