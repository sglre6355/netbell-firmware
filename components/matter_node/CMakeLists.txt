idf_component_register(
    SRCS src/matter_node.cpp src/pairing_code.cpp
    INCLUDE_DIRS include
    REQUIRES core
    PRIV_REQUIRES bootloader_support bt esp_hw_support espressif__esp_matter)

# Matter's own headers use functions of ESP-IDF that are marked as deprecated.
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-deprecated-declarations)
