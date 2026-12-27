# A new face needs no line here. ESP-IDF also runs this file as a script, only for the requirements, and a
# script cannot use CONFIGURE_DEPENDS.
if(NOT CMAKE_BUILD_EARLY_EXPANSION)
    file(GLOB sources CONFIGURE_DEPENDS ${CMAKE_CURRENT_LIST_DIR}/src/*.cpp)
endif()

idf_component_register(
    SRCS ${sources}
    INCLUDE_DIRS include
    REQUIRES lvgl__lvgl
    PRIV_REQUIRES fonts)
