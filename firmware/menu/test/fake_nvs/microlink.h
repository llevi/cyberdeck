#pragma once
#include "nvs.h"
typedef struct { bool (*seal)(const char* name, const uint8_t* key32, uint8_t* box60); bool (*open)(const char* name, const uint8_t* box60, uint8_t* key32); } microlink_key_guard_t; extern const microlink_key_guard_t* microlink_key_guard;
inline esp_err_t microlink_factory_reset() { flash.m["microlink"].clear(); return ESP_OK; }
