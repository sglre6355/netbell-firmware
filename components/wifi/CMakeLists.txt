idf_component_register(
    SRCS src/wifi.cpp
    INCLUDE_DIRS include
    REQUIRES core
    PRIV_REQUIRES esp_event esp_netif esp_timer esp_wifi)
