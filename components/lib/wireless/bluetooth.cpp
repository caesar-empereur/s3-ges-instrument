#include "bluetooth.h"

#if WIRELESS_BLUETOOTH_ENABLED

#include <BLE2902.h>
#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLEUtils.h>

#include "esp_log.h"

namespace {

static const char *TAG = "bluetooth";
static constexpr char DEVICE_NAME[] = "P4-C6-BLE";
static constexpr char SERVICE_UUID[] = "4fafc201-1fb5-459e-8fcc-c5c9c331914b";
static constexpr char CHARACTERISTIC_UUID[] = "beb5483e-36e1-4688-b7f5-ea07361b26a8";

static BLECharacteristic *test_characteristic = nullptr;
static bool initialized = false;

class ServerCallbacks final : public BLEServerCallbacks {
public:
    void onConnect(BLEServer *server) override
    {
        (void)server;
        ESP_LOGI(TAG, "BLE phone connected");
    }

    void onDisconnect(BLEServer *server) override
    {
        ESP_LOGI(TAG, "BLE phone disconnected, restarting advertising");
        if (server != nullptr) {
            server->startAdvertising();
        }
    }
};

class CharacteristicCallbacks final : public BLECharacteristicCallbacks {
public:
    void onRead(BLECharacteristic *characteristic) override
    {
        (void)characteristic;
        ESP_LOGI(TAG, "BLE characteristic read");
    }

    void onWrite(BLECharacteristic *characteristic) override
    {
        if (characteristic == nullptr) {
            return;
        }

        String value = characteristic->getValue();
        ESP_LOGI(TAG, "BLE characteristic write, length=%u, value=%s",
                 static_cast<unsigned>(value.length()), value.c_str());

        // 将手机写入的数据原样通知回手机，方便测试双向通信。
        characteristic->setValue(value);
        characteristic->notify();
    }
};

} // namespace

bool bluetooth_init(void)
{
    if (initialized) {
        return true;
    }

    ESP_LOGI(TAG, "Starting BLE test service");
    if (!BLEDevice::init(DEVICE_NAME)) {
        ESP_LOGE(TAG, "BLEDevice::init failed");
        return false;
    }

    BLEServer *server = BLEDevice::createServer();
    if (server == nullptr) {
        ESP_LOGE(TAG, "BLE server creation failed");
        return false;
    }
    server->setCallbacks(new ServerCallbacks());

    BLEService *service = server->createService(SERVICE_UUID);
    if (service == nullptr) {
        ESP_LOGE(TAG, "BLE service creation failed");
        return false;
    }

    test_characteristic = service->createCharacteristic(
        CHARACTERISTIC_UUID,
        BLECharacteristic::PROPERTY_READ |
        BLECharacteristic::PROPERTY_WRITE |
        BLECharacteristic::PROPERTY_NOTIFY);
    if (test_characteristic == nullptr) {
        ESP_LOGE(TAG, "BLE characteristic creation failed");
        return false;
    }

    test_characteristic->setCallbacks(new CharacteristicCallbacks());
    test_characteristic->addDescriptor(new BLE2902());
    test_characteristic->setValue("hello from P4-C6");
    service->start();

    BLEAdvertising *advertising = BLEDevice::getAdvertising();
    advertising->addServiceUUID(SERVICE_UUID);
    advertising->setScanResponse(true);
    advertising->setMinPreferred(0x06);
    advertising->setMaxPreferred(0x12);
    BLEDevice::startAdvertising();

    initialized = true;
    ESP_LOGI(TAG, "BLE advertising started: name=%s", DEVICE_NAME);
    ESP_LOGI(TAG, "BLE service UUID: %s", SERVICE_UUID);
    ESP_LOGI(TAG, "BLE characteristic UUID: %s", CHARACTERISTIC_UUID);
    return true;
}

#else

bool bluetooth_init(void)
{
    return false;
}

#endif // WIRELESS_BLUETOOTH_ENABLED
