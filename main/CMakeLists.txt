idf_component_register(
    SRCS device.cpp main.cpp
    REQUIRES
        bell_motor ble_setup core core_task files inputs io_expander lan_page lcd matter_node mqtt_remote speaker
        storage system_clock ui updater wifi
        bootloader_support esp_app_format esp_event esp_hw_support esp_netif esp_system)
