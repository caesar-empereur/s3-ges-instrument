#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

enum { ELM_LINES=48, ELM_WIDTH=19 };
typedef struct {
    char command[10], reply[ELM_WIDTH+1];
} elm_line_t;
typedef struct {
    bool connected, responded;
    uint32_t connected_at, ecu_at, session;
    char name[40], version[48], protocol[64];
} elm_link_t;
typedef struct {
    unsigned head, count;
    elm_line_t lines[ELM_LINES];
} elm_history_t;

#ifdef __cplusplus
extern "C" {
#endif
// Passing NULL for history freezes the viewer, never the BLE poller.
void elm_diag_read(elm_link_t *link, elm_history_t *history);
#ifdef __cplusplus
}
#endif
static inline bool elm_ecu_live(const elm_link_t *link,uint32_t now){
    return link->connected && link->responded && now-link->ecu_at<=3500;
}
static inline const elm_line_t *elm_history_at(const elm_history_t *h,unsigned oldest_index){
    if(oldest_index>=h->count) return NULL;
    return &h->lines[(h->head+ELM_LINES-h->count+oldest_index)%ELM_LINES];
}
