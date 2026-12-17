#include "map-sd.h"

#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "esp_heap_caps.h"
#include "esp_vfs_fat.h"
#include "sdmmc_cmd.h"
#include "driver/gpio.h"
#include "driver/sdmmc_host.h"
#include "soc/soc_caps.h"
#include "../pins/pin-config.h"

#if SOC_SDMMC_IO_POWER_EXTERNAL
#include "sd_pwr_ctrl_by_on_chip_ldo.h"
#endif

#include <sys/stat.h>
#include <stdio.h>
#include <atomic>
#include "diskio_sdmmc.h"
#include "ff.h"
#include <string.h>

static const char * TAG = "map_sd";

static std::atomic<sdmmc_card_t *> s_card{nullptr};
static std::atomic<esp_err_t> s_last_error{ESP_ERR_INVALID_STATE};
static int64_t s_next_retry_us;

#if SOC_SDMMC_IO_POWER_EXTERNAL
static sd_pwr_ctrl_handle_t s_pwr_ctrl_handle;
#endif

static const char * err_to_name(esp_err_t err)
{
    return err == ESP_OK ? "OK" : esp_err_to_name(err);
}

static esp_err_t mount_once_unlocked(void)
{
    if(s_card != NULL) {
        return ESP_OK;
    }

    int64_t now_us = esp_timer_get_time();
    if(now_us < s_next_retry_us) {
        return s_last_error;
    }

    esp_vfs_fat_sdmmc_mount_config_t mount_config = {
        .format_if_mount_failed = false,
        .max_files = 16,
        .allocation_unit_size = 16 * 1024,
        .disk_status_check_enable = false,
        .use_one_fat = false,
    };

    sdmmc_host_t host = SDMMC_HOST_DEFAULT();
    host.max_freq_khz = SDMMC_FREQ_DEFAULT;
    esp_err_t ret = ESP_OK;

#if SOC_SDMMC_IO_POWER_EXTERNAL
    sd_pwr_ctrl_ldo_config_t ldo_config = {
        .ldo_chan_id = PIN_SDMMC_LDO_CHANNEL,
    };
    if(s_pwr_ctrl_handle == NULL) {
        ret = sd_pwr_ctrl_new_on_chip_ldo(&ldo_config, &s_pwr_ctrl_handle);
        if(ret != ESP_OK) {
            ESP_LOGE(TAG, "Failed to create SD LDO power control: %s", esp_err_to_name(ret));
            s_last_error = ret;
            s_next_retry_us = now_us + 2000000;
            return ret;
        }
    }
    host.pwr_ctrl_handle = s_pwr_ctrl_handle;
#endif

    sdmmc_slot_config_t slot_config = SDMMC_SLOT_CONFIG_DEFAULT();
    slot_config.width = 1;

#ifdef CONFIG_SOC_SDMMC_USE_GPIO_MATRIX
    slot_config.clk = PIN_SDMMC_CLK;
    slot_config.cmd = PIN_SDMMC_CMD;
    slot_config.d0 = PIN_SDMMC_D0;
    slot_config.d1 = PIN_SDMMC_D1;
    slot_config.d2 = PIN_SDMMC_D2;
    slot_config.d3 = PIN_SDMMC_D3;
#endif
    slot_config.flags |= SDMMC_SLOT_FLAG_INTERNAL_PULLUP;

    ESP_LOGI(TAG, "Mounting SDMMC 1-bit card at %s: CLK=%d CMD=%d D0=%d D1=%d D2=%d D3=%d",
             MAP_SD_MOUNT_POINT, PIN_SDMMC_CLK, PIN_SDMMC_CMD, PIN_SDMMC_D0,
             PIN_SDMMC_D1, PIN_SDMMC_D2, PIN_SDMMC_D3);

    ESP_LOGI(TAG,"internal free=%u largest DMA=%u",
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL));
    sdmmc_card_t * mounted_card = nullptr;
    ret = esp_vfs_fat_sdmmc_mount(MAP_SD_MOUNT_POINT, &host, &slot_config,
                                  &mount_config, &mounted_card);
    if(ret != ESP_OK) {
        ESP_LOGE(TAG, "SD mount failed: %s", esp_err_to_name(ret));
        s_last_error = ret;
        s_next_retry_us = now_us + 2000000;
        s_card = NULL;
        return ret;
    }

    struct stat st;
    if(stat(MAP_SD_TEST_TILE_PATH, &st) != 0) {
        ESP_LOGW(TAG, "SD mounted, but test tile is missing: %s",
                 MAP_SD_TEST_TILE_PATH);
    }

    s_card.store(mounted_card);
    sdmmc_card_print_info(stdout, mounted_card);
    ESP_LOGI(TAG, "SD mounted");
    s_last_error = ESP_OK;
    return ESP_OK;
}

esp_err_t map_sd_mount_once(void)
{
    // Only I/O workers call this. Let concurrent readers share the first mount.
    static StaticSemaphore_t storage;
    static SemaphoreHandle_t lock=xSemaphoreCreateMutexStatic(&storage);
    if(!xSemaphoreTake(lock,pdMS_TO_TICKS(5000))) return ESP_ERR_TIMEOUT;
    esp_err_t result = mount_once_unlocked();
    xSemaphoreGive(lock);
    return result;
}

bool map_sd_is_mounted(void)
{
    return s_card != NULL;
}

const char * map_sd_last_error(void)
{
    return err_to_name(s_last_error);
}

esp_err_t map_sd_get_info(map_sd_info_t * info)
{
    if(info == nullptr) return ESP_ERR_INVALID_ARG;
    *info = {};
    esp_err_t err = map_sd_mount_once();
    if(err != ESP_OK) return err;
    err = esp_vfs_fat_info(MAP_SD_MOUNT_POINT, &info->total_bytes, &info->free_bytes);
    if(err != ESP_OK) return err;
    info->used_bytes = info->total_bytes >= info->free_bytes ?
                       info->total_bytes - info->free_bytes : 0;
    BYTE drive = ff_diskio_get_pdrv_card(s_card.load());
    if(drive == 0xff) return ESP_ERR_INVALID_STATE;
    char volume[8];
    snprintf(volume, sizeof(volume), "%u:", (unsigned)drive);
    DWORD free_clusters;
    FATFS * filesystem = nullptr;
    if(f_getfree(volume, &free_clusters, &filesystem) != FR_OK || !filesystem) return ESP_FAIL;
    const char * type = "Unknown";
    switch(filesystem->fs_type) {
        case FS_FAT12: type = "FAT12"; break;
        case FS_FAT16: type = "FAT16"; break;
        case FS_FAT32: type = "FAT32"; break;
        case FS_EXFAT: type = "exFAT"; break;
    }
    snprintf(info->filesystem, sizeof(info->filesystem), "%s", type);
    return ESP_OK;
}
