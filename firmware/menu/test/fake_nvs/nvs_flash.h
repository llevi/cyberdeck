#pragma once
#include "nvs.h"
inline esp_err_t nvs_flash_deinit() { flash.up = false; return ESP_OK; } inline esp_err_t nvs_flash_erase() { if (flash.up) return ESP_FAIL; flash.m.clear(); flash.old.clear(); flash.erases++; return ESP_OK; } inline esp_err_t nvs_flash_init() { flash.up = true; return ESP_OK; }
