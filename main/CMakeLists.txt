idf_component_register(
    SRCS main.cpp
    REQUIRES
        fonts lvgl__lvgl espressif__esp_matter espressif__cjson nvs_flash esp_http_server espressif__mqtt esp_https_ota
        mbedtls app_update bt esp_wifi espressif__mdns esp_lcd esp_driver_i2c esp_driver_i2s
        esp_driver_ledc esp_driver_gpio esp_timer)

# Matter's headers use std::is_trivial, which C++26 deprecates.
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-deprecated-declarations)
