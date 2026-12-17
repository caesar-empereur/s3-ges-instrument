#pragma once
#include <stdint.h>

// Display task API, except osm_cached which is called by the SD worker.
bool osm_wifi_ready();
bool osm_request(const char *key);
bool osm_active(const char *key);
bool osm_cached(const char *key, uint16_t **pixels);
bool osm_take(char *key, uint16_t **pixels, bool *cached);
bool osm_backoff();
bool osm_complete();
