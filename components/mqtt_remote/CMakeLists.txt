idf_component_register(
    SRCS src/mqtt_remote.cpp
    INCLUDE_DIRS include
    REQUIRES core_task
    PRIV_REQUIRES espressif__mqtt mbedtls)
