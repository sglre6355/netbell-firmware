idf_component_register(
    SRCS src/host_name.cpp src/lan_page.cpp
    INCLUDE_DIRS include
    REQUIRES core_task esp_http_server files
    PRIV_REQUIRES api esp_netif espressif__mdns
    EMBED_TXTFILES src/page.html)
