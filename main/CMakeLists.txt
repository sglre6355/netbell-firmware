idf_component_register(
    SRCS device.cpp main.cpp
    REQUIRES
        bell_motor core core_task faces inputs io_expander lcd speaker storage system_clock ui
        bootloader_support esp_app_format esp_hw_support esp_system)
