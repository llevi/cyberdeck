#pragma once
#include <stdlib.h>
inline void esp_fill_random(void* d, size_t n) { for (size_t i = 0; i < n; i++) ((uint8_t*)d)[i] = rand(); }
