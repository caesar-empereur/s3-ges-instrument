#ifndef BEEPER_H
#define BEEPER_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void beeper_init(void);
void beeper_set_enabled(bool enabled);
void beeper_set_volume(uint8_t volume);
void beeper_beep(uint32_t freq_hz, uint32_t duration_ms);
/* Optional cancellation predicate; checked while the tone is playing. */
void beeper_beep_while(uint32_t freq_hz, uint32_t duration_ms, bool (*keep_playing)(void));
void beeper_play_click(void);
void beeper_play_startup(void);

#ifdef __cplusplus
}
#endif

#endif
