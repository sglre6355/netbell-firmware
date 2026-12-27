idf_component_register(
    SRCS src/system_clock.cpp
    INCLUDE_DIRS include
    REQUIRES core
    PRIV_REQUIRES esp_event esp_netif esp_timer)
