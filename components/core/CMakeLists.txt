include(${CMAKE_CURRENT_LIST_DIR}/sources.cmake)
idf_component_register(SRCS ${core_sources} INCLUDE_DIRS include)
