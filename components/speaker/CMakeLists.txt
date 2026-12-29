idf_component_register(
    SRCS src/i2s_speaker.cpp src/pulse_modulator.cpp src/sample_clock.cpp src/tones.cpp src/volume.cpp
    INCLUDE_DIRS include
    REQUIRES core files
    PRIV_REQUIRES esp_driver_gpio esp_driver_gptimer esp_driver_i2s esp_driver_ledc esp_rom esp_timer)

# It makes 5 million pulses per second.
set_source_files_properties(src/pulse_modulator.cpp PROPERTIES COMPILE_OPTIONS -O2)
