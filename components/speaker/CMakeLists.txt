idf_component_register(
    SRCS src/i2s_speaker.cpp src/tones.cpp
    INCLUDE_DIRS include
    REQUIRES core
    PRIV_REQUIRES esp_driver_gpio esp_driver_i2s esp_rom)
