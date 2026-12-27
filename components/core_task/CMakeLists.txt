idf_component_register(
    SRCS src/core_task.cpp
    INCLUDE_DIRS include
    REQUIRES core inputs
    PRIV_REQUIRES esp_system)
