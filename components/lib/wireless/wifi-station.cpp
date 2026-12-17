#include "wifi-station.h"

#if WIRELESS_WIFI_ENABLED

#include <string.h>

#include "esp_event.h"
#include "esp_hosted.h"
#include "esp_hosted_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "lwip/inet.h"

namespace {

constexpr EventBits_t WIFI_CONNECTED_BIT = BIT0;
constexpr EventBits_t WIFI_FAIL_BIT = BIT1;
constexpr int WIFI_MAXIMUM_RETRY = 5;

static const char *TAG = "wifi-station";
static EventGroupHandle_t wifi_event_group = nullptr;
static esp_netif_t *wifi_netif = nullptr;
static esp_event_handler_instance_t wifi_event_instance = nullptr;
static esp_event_handler_instance_t ip_event_instance = nullptr;
static esp_event_handler_instance_t hosted_event_instance = nullptr;
static int retry_count = 0;
static bool initialized = false;
static bool wifi_started = false;
static wifi_config_t wifi_config = {};

static void wifi_status_log_task(void *arg)
{
    (void)arg;

    for (;;) {
        if (!wifi_started) {
            ESP_LOGI(TAG, "WiFi status: waiting for ESP-Hosted transport");
        } else if (wifi_station_is_connected()) {
            ESP_LOGI(TAG, "WiFi status: connected to SSID %s",
                     WIFI_STA_SSID);
        } else {
            ESP_LOGI(TAG, "WiFi status: connecting to SSID %s (retry %d/%d)",
                     WIFI_STA_SSID, retry_count, WIFI_MAXIMUM_RETRY);
        }

        vTaskDelay(pdMS_TO_TICKS(WIFI_STATUS_LOG_INTERVAL_MS));
    }
}

static void start_wifi_driver(void)
{
    if (wifi_started) {
        return;
    }

    wifi_init_config_t init_config = WIFI_INIT_CONFIG_DEFAULT();
    esp_err_t err = esp_wifi_init(&init_config);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_wifi_init failed: %s", esp_err_to_name(err));
        return;
    }

    err = esp_wifi_set_mode(WIFI_MODE_STA);
    if (err == ESP_OK) {
        err = esp_wifi_set_config(WIFI_IF_STA, &wifi_config);
    }
    if (err == ESP_OK) {
        err = esp_wifi_set_ps(WIFI_PS_NONE);
    }
    if (err == ESP_OK) {
        err = esp_wifi_start();
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "WiFi driver start failed: %s", esp_err_to_name(err));
        return;
    }

    wifi_started = true;
    ESP_LOGI(TAG, "WiFi STA started, connecting to SSID: %s", WIFI_STA_SSID);
}

static void wifi_event_handler(void *arg, esp_event_base_t event_base,
                               int32_t event_id, void *event_data)
{
    (void)arg;

    if (event_base == ESP_HOSTED_EVENT &&
        event_id == ESP_HOSTED_EVENT_TRANSPORT_UP) {
        ESP_LOGI(TAG, "ESP-Hosted transport is ready, starting WiFi");
        start_wifi_driver();
        return;
    }

    if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_START) {
        retry_count = 0;
        esp_wifi_connect();
        return;
    }

    if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_DISCONNECTED) {
        if (retry_count < WIFI_MAXIMUM_RETRY) {
            ++retry_count;
            esp_wifi_connect();
            ESP_LOGW(TAG, "WiFi disconnected, retry %d/%d",
                     retry_count, WIFI_MAXIMUM_RETRY);
        } else {
            xEventGroupSetBits(wifi_event_group, WIFI_FAIL_BIT);
            ESP_LOGE(TAG, "WiFi connection failed after %d retries",
                     WIFI_MAXIMUM_RETRY);
        }
        return;
    }

    if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
        const auto *event = static_cast<const ip_event_got_ip_t *>(event_data);
        retry_count = 0;
        xEventGroupClearBits(wifi_event_group, WIFI_FAIL_BIT);
        xEventGroupSetBits(wifi_event_group, WIFI_CONNECTED_BIT);
        ESP_LOGI(TAG, "WiFi connected, IP: " IPSTR, IP2STR(&event->ip_info.ip));
    }
}

} // namespace

bool wifi_station_init(void)
{
    if (initialized) {
        return true;
    }

    wifi_event_group = xEventGroupCreate();
    if (wifi_event_group == nullptr) {
        ESP_LOGE(TAG, "Failed to create WiFi event group");
        return false;
    }

    esp_err_t err = esp_netif_init();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_LOGE(TAG, "esp_netif_init failed: %s", esp_err_to_name(err));
        return false;
    }

    err = esp_event_loop_create_default();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_LOGE(TAG, "event loop init failed: %s", esp_err_to_name(err));
        return false;
    }

    wifi_netif = esp_netif_create_default_wifi_sta();
    if (wifi_netif == nullptr) {
        ESP_LOGE(TAG, "Failed to create default WiFi STA netif");
        return false;
    }

    ESP_ERROR_CHECK(esp_event_handler_instance_register(
        WIFI_EVENT, ESP_EVENT_ANY_ID, &wifi_event_handler, nullptr,
        &wifi_event_instance));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(
        IP_EVENT, IP_EVENT_STA_GOT_IP, &wifi_event_handler, nullptr,
        &ip_event_instance));

    strncpy(reinterpret_cast<char *>(wifi_config.sta.ssid), WIFI_STA_SSID,
            sizeof(wifi_config.sta.ssid) - 1);
    strncpy(reinterpret_cast<char *>(wifi_config.sta.password), WIFI_STA_PASSWORD,
            sizeof(wifi_config.sta.password) - 1);
    wifi_config.sta.threshold.authmode = WIFI_AUTH_WPA2_PSK;
    wifi_config.sta.pmf_cfg.capable = true;
    wifi_config.sta.pmf_cfg.required = false;

    ESP_ERROR_CHECK(esp_event_handler_instance_register(
        ESP_HOSTED_EVENT, ESP_EVENT_ANY_ID, &wifi_event_handler, nullptr,
        &hosted_event_instance));

    if (xTaskCreate(wifi_status_log_task, "wifi_status_log", 3072, nullptr,
                    1, nullptr) != pdPASS) {
        ESP_LOGE(TAG, "Failed to create WiFi status log task");
        return false;
    }

    initialized = true;

    ESP_LOGI(TAG, "Connecting to ESP-Hosted slave over SDIO...");
    err = esp_hosted_connect_to_slave();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "ESP-Hosted slave connection failed: %s",
                 esp_err_to_name(err));
        ESP_LOGE(TAG, "WiFi STA will not start until the P4-C6 SDIO link is ready");
        return false;
    }

    ESP_LOGI(TAG, "ESP-Hosted slave connection established");
    // If the transport became ready before the event handler was registered,
    // the event may already have been consumed. Start the remote WiFi driver
    // explicitly as a safe fallback.
    if (!wifi_started) {
        start_wifi_driver();
    }
    return true;
}

bool wifi_station_is_connected(void)
{
    if (wifi_event_group == nullptr) {
        return false;
    }
    return (xEventGroupGetBits(wifi_event_group) & WIFI_CONNECTED_BIT) != 0;
}

#else

bool wifi_station_init(void)
{
    return false;
}

bool wifi_station_is_connected(void)
{
    return false;
}

#endif // WIRELESS_WIFI_ENABLED
