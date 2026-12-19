#ifndef BUTTON_H
#define BUTTON_H
#include <stdint.h>

/*
 * Reverse the up/down actions in the configuration menu.
 * 1: the lower (RIGHT_DOWN) button selects the previous item and scrolls up.
 * 0: the lower (RIGHT_DOWN) button selects the next item and scrolls down.
 */
#define BUTTON_MENU_SCROLL_REVERSED 1

#ifdef __cplusplus
extern "C" {
#endif

void button_init(void);
void button_poll(void);
uint32_t power_held_ms(void);

#ifdef __cplusplus
}
#endif

#endif
