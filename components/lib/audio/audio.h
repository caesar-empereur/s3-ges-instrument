#ifndef AUDIO_H
#define AUDIO_H


#include "../configui/global_config.h"
#include <stdbool.h>
#include <stdint.h>

#if !APP_BEEPER_ENABLED

static inline void audio_init(void) {}
static inline bool audio_is_ready(void) { return false; }
static inline void audio_set_enabled(bool enabled) { (void)enabled; }
static inline void audio_set_volume(uint8_t volume) { (void)volume; }
static inline void audio_beep_play(void) {}
static inline void audio_menu_tick(void) {}

#else
#include "beeper.h"
#include "../configui/config-save.h"

static inline void audio_menu_tick(void)
{
    beeper_menu_tick();
}

static inline void audio_init(void)
{
    beeper_init();
    beeper_set_enabled(config_beep_enable != 0);
    beeper_set_volume(config_beep_volume);
}

static inline bool audio_is_ready(void)
{
    return beeper_ready();
}

static inline void audio_set_enabled(bool enabled)
{
    config_beep_enable = enabled ? 1 : 0;
    beeper_set_enabled(enabled);
}

static inline void audio_set_volume(uint8_t volume)
{
    if(volume > 100) {
        volume = 100;
    }
    config_beep_volume = volume;
    beeper_set_volume(volume);
}

static inline void audio_beep_play(void)
{
    if(!config_beep_enable) {
        return;
    }

    uint8_t volume = config_beep_volume;
    if(volume > 100) {
        volume = 100;
    }
    beeper_set_volume(volume);
    beeper_play_click();
}

#endif
#endif
