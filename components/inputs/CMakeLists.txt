idf_component_register(
    SRCS src/inputs.cpp
    INCLUDE_DIRS include
    REQUIRES io_expander
    PRIV_REQUIRES esp_driver_gpio)
