#ifndef BEEPER_H
#define BEEPER_H

#include <stdbool.h>
#include "alert-policy.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void beeper_init(void);
void beeper_set_enabled(bool enabled);
void beeper_set_volume(uint8_t volume);
void beeper_play_click(void);
void beeper_menu_tick(void);
void beeper_system(voice_id_t id);
void beeper_cancel_power(bool shutdown);
void beeper_page(int page, alert_t warning, voice_id_t prompt, bool fix);
bool beeper_ready(void);

#ifdef __cplusplus
}
#endif

#endif
