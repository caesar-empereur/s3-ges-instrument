#pragma once
#include <stdbool.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct {
    bool initialized,connected,fusion_enabled,bias_ready,rest_confirmed;
    float a[3],g[3],temperature_c;
    uint32_t sample_count;
} qmi_diag_t;
bool qmi_remount(void);
void qmi_diag_get(qmi_diag_t *d);
#ifdef __cplusplus
}
#endif
