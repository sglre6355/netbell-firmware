idf_component_register(
    SRCS src/ble_setup.cpp src/improv.cpp src/message.cpp
    INCLUDE_DIRS include
    REQUIRES core_task
    PRIV_REQUIRES api bt files updater wifi)
