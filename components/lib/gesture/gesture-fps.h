#ifndef GESTURE_FPS_H
#define GESTURE_FPS_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

void gesture_fps_set_active(bool active);
void gesture_fps_frame_presented(void);

#ifdef __cplusplus
}
#endif

#endif
