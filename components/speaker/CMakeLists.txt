idf_component_register(
    SRCS src/i2s_speaker.cpp src/tones.cpp src/volume.cpp
    INCLUDE_DIRS include
    REQUIRES core files
    PRIV_REQUIRES esp_driver_gpio esp_driver_i2s esp_rom)
