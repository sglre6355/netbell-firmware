idf_component_register(
    SRCS src/bell_motor.cpp
    INCLUDE_DIRS include
    REQUIRES core io_expander
    PRIV_REQUIRES esp_driver_ledc esp_timer)
