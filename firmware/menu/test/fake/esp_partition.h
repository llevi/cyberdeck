#pragma once
#include <stdint.h>
#include <string.h>
struct esp_partition_t { int x; };
enum { ESP_OK = 0, ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_SPIFFS };
extern uint8_t flashStart[8192];
inline const esp_partition_t* esp_partition_find_first(int, int, const char*) { static esp_partition_t p; return &p; }
inline int esp_partition_read(const esp_partition_t*, uint32_t at, void* to, size_t n) { memcpy(to, flashStart + at, n); return ESP_OK; }
