idf_component_register(
    SRCS src/lcd.cpp
    INCLUDE_DIRS include
    REQUIRES io_expander
    PRIV_REQUIRES esp_lcd esp_driver_gpio esp_rom)
