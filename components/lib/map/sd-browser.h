#pragma once
#include "map-sd.h"
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif
#define SD_BROWSER_PAGE_SIZE 5
#define SD_BROWSER_PATH_MAX 512
typedef struct {
    char name[256];
    bool directory;
    uint64_t size_bytes;
} sd_browser_entry_t;
typedef struct {
    uint32_t request_id;
    uint32_t page;
    esp_err_t error;
    map_sd_info_t info;
    char path[SD_BROWSER_PATH_MAX];
    unsigned count;
    bool has_more;
    sd_browser_entry_t entries[SD_BROWSER_PAGE_SIZE];
} sd_browser_result_t;

/* UI-thread calls. Directory I/O and capacity scans run on a worker task. */
bool sd_browser_init(void);
uint32_t sd_browser_request(const char * path, uint32_t page);
bool sd_browser_take_result(sd_browser_result_t * result);
bool sd_browser_join_path(const char * path, const char * name, char * out, size_t size);
void sd_browser_parent_path(char * path);
#ifdef __cplusplus
}
#endif
