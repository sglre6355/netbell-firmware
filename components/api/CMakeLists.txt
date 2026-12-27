idf_component_register(
    SRCS src/api.cpp
    INCLUDE_DIRS include
    REQUIRES core
    PRIV_REQUIRES espressif__cjson)
