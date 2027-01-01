idf_component_register(
    SRCS src/lcd.cpp
    INCLUDE_DIRS include
    REQUIRES io_expander
    PRIV_REQUIRES esp_lcd esp_driver_dma esp_driver_gpio esp_driver_ledc esp_rom)

# See lcd.cpp
target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=gdma_link_mount_buffers")
