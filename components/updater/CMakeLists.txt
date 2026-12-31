idf_component_register(
    SRCS src/update_log.cpp src/updater.cpp
    INCLUDE_DIRS include
    REQUIRES core_task
    PRIV_REQUIRES app_update esp_app_format bootloader_support esp_http_client esp_timer mbedtls)
