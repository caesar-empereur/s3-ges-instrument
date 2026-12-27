#undef nvs_open
#define nvs_open(...) 0
#define nvs_set_u8(...) 0
#define nvs_get_u8(...) -1
#define nvs_set_u32(...) 0
#define nvs_get_u32(...) -1
#define nvs_flash_init() 0
#define nvs_flash_erase() 0
#define ESP_ERR_NVS_NO_FREE_PAGES -2
#define ESP_ERR_NVS_NEW_VERSION_FOUND -3
#define ESP_ERR_NVS_NOT_FOUND -1
