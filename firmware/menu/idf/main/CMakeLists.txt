file(GLOB S ${CMAKE_CURRENT_LIST_DIR}/src/*.cpp)
idf_component_register(SRCS ${S} INCLUDE_DIRS src PRIV_REQUIRES arduino microlink u8g2 RadioLib esp_http_client app_update nvs_flash esp_wifi esp_netif esp_event mbedtls esp_driver_i2c esp_driver_gpio)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-missing-field-initializers -Wno-implicit-fallthrough)
