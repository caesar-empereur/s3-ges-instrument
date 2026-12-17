#include "sd-browser.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "freertos/idf_additions.h"
#include <dirent.h>
#include <sys/stat.h>
#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <limits.h>

struct BrowserRequest {
    uint32_t id;
    uint32_t page;
    char path[SD_BROWSER_PATH_MAX];
};
static QueueHandle_t request_queue;
static QueueHandle_t result_queue;
static uint32_t request_id;

static bool valid_path(const char * path)
{
    const size_t root_len = strlen(MAP_SD_MOUNT_POINT);
    if(!path || strlen(path) >= SD_BROWSER_PATH_MAX ||
       strncmp(path, MAP_SD_MOUNT_POINT, root_len) != 0 ||
       (path[root_len] != '\0' && path[root_len] != '/') || strchr(path, '\\')) return false;
    const char * component = path + root_len;
    while(*component) {
        ++component; // Skip the separator.
        const char * end = strchr(component, '/');
        size_t length = end ? (size_t)(end - component) : strlen(component);
        if(length == 0 || (length == 1 && component[0] == '.') ||
           (length == 2 && component[0] == '.' && component[1] == '.')) return false;
        if(!end) break;
        component = end;
    }
    return true;
}

bool sd_browser_join_path(const char * path, const char * name, char * out, size_t size)
{
    if(!valid_path(path) || !name || !out || !size || !name[0] ||
       !strcmp(name, ".") || !strcmp(name, "..") || strchr(name, '/') || strchr(name, '\\')) return false;
    int length = snprintf(out, size, "%s/%s", path, name);
    return length >= 0 && (size_t)length < size && valid_path(out);
}

void sd_browser_parent_path(char * path)
{
    if(!path) return;
    if(!valid_path(path)) { snprintf(path, SD_BROWSER_PATH_MAX, "%s", MAP_SD_MOUNT_POINT); return; }
    char * slash = strrchr(path, '/');
    if(slash && slash >= path + strlen(MAP_SD_MOUNT_POINT)) *slash = '\0';
}

static void scan(const BrowserRequest & request, sd_browser_result_t & result)
{
    result = {};
    result.request_id = request.id;
    result.page = request.page;
    snprintf(result.path, sizeof(result.path), "%s", request.path);
    result.error = map_sd_get_info(&result.info);
    if(result.error != ESP_OK) return;
    DIR * directory = opendir(request.path);
    if(!directory) { result.error = ESP_FAIL; return; }
    uint32_t skip = request.page * SD_BROWSER_PAGE_SIZE;
    uint32_t seen = 0;
    for(;;) {
        errno = 0;
        struct dirent * entry = readdir(directory);
        if(!entry) { if(errno) result.error = ESP_FAIL; break; }
        if(!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, "..")) continue;
        if(++seen % 64 == 0) {
            vTaskDelay(1);
            if(uxQueueMessagesWaiting(request_queue)) { result.error = ESP_ERR_INVALID_STATE; break; }
        }
        if(skip) { --skip; continue; }
        if(result.count == SD_BROWSER_PAGE_SIZE) { result.has_more = true; break; }
        char full_path[SD_BROWSER_PATH_MAX];
        if(!sd_browser_join_path(request.path, entry->d_name, full_path, sizeof(full_path))) {
            result.error = ESP_ERR_INVALID_SIZE;
            break;
        }
        struct stat st;
        if(stat(full_path, &st) != 0) { result.error = ESP_FAIL; break; }
        sd_browser_entry_t & item = result.entries[result.count++];
        snprintf(item.name, sizeof(item.name), "%s", entry->d_name);
        item.directory = S_ISDIR(st.st_mode);
        item.size_bytes = item.directory ? 0 : (uint64_t)st.st_size;
    }
    closedir(directory);
    if(result.error != ESP_OK) result.count = 0;
}

static void browser_worker(void *)
{
    BrowserRequest request;
    sd_browser_result_t result;
    for(;;) {
        if(xQueueReceive(request_queue, &request, portMAX_DELAY) != pdTRUE) continue;
        scan(request, result);
        ESP_LOGI("sd_browser","page=%lu entries=%u fs=%s total=%llu result=%s stack_free=%u",
                 (unsigned long)result.page,result.count,result.info.filesystem,
                 (unsigned long long)result.info.total_bytes,esp_err_to_name(result.error),
                 (unsigned)uxTaskGetStackHighWaterMark(nullptr));
        xQueueOverwrite(result_queue, &result);
    }
}

bool sd_browser_init(void)
{
    if(request_queue) return true;
    constexpr uint32_t caps=MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;
    ESP_LOGI("sd_browser","start: largest internal=%u external=%u",
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
             (unsigned)heap_caps_get_largest_free_block(caps));
    request_queue = xQueueCreateWithCaps(1, sizeof(BrowserRequest), caps);
    result_queue = xQueueCreateWithCaps(1, sizeof(sd_browser_result_t), caps);
    if(request_queue && result_queue &&
       xTaskCreateWithCaps(browser_worker, "sd_browser", 12288, nullptr, 1, nullptr, caps) == pdPASS) return true;
    ESP_LOGE("sd_browser","allocation failed: request=%d result=%d",!!request_queue,!!result_queue);
    if(request_queue) vQueueDeleteWithCaps(request_queue);
    if(result_queue) vQueueDeleteWithCaps(result_queue);
    request_queue = result_queue = nullptr;
    return false;
}

uint32_t sd_browser_request(const char * path, uint32_t page)
{
    if(!request_queue || !valid_path(path) || page > UINT32_MAX / SD_BROWSER_PAGE_SIZE) return 0;
    BrowserRequest request = {};
    if(++request_id == 0) ++request_id;
    request.id = request_id;
    request.page = page;
    snprintf(request.path, sizeof(request.path), "%s", path);
    xQueueOverwrite(request_queue, &request);
    return request.id;
}

bool sd_browser_take_result(sd_browser_result_t * result)
{
    return result && result_queue && xQueueReceive(result_queue, result, 0) == pdTRUE;
}
