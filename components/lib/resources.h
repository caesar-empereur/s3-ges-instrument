#pragma once
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Synchronous callback on the caller's task. No file handles or pointers escape.
typedef void (*resource_progress_t)(void *ctx, unsigned processed, unsigned total);
void resources_init(resource_progress_t progress, void *ctx);
const uint8_t *resource_atlas(void);
const uint8_t *resource_voices(void);
unsigned resource_voice_size(void);
bool resource_background(unsigned index, uint16_t *pixels);

#ifdef __cplusplus
}
#endif
