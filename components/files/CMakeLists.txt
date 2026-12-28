include(${CMAKE_CURRENT_LIST_DIR}/sources.cmake)
idf_component_register(
    SRCS ${files_sources} src/device_files.cpp
    INCLUDE_DIRS include
    REQUIRES core
    PRIV_REQUIRES core_task espressif__cjson esp_partition esp_timer
    EMBED_TXTFILES ../../faces/analog.json)
