#pragma once
#include <stdint.h>
typedef int esp_err_t;
#define ESP_OK 0
typedef struct { uint64_t pin_bit_mask; int mode, pull_up_en, pull_down_en, intr_type; } gpio_config_t;
enum { GPIO_MODE_INPUT = 1, GPIO_MODE_OUTPUT, GPIO_MODE_INPUT_OUTPUT_OD, GPIO_PULLUP_ENABLE = 1 };
esp_err_t gpio_config(const gpio_config_t *c);
esp_err_t gpio_set_level(int pin, uint32_t v);
int gpio_get_level(int pin);
