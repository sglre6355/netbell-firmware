idf_component_register(
    SRCS src/display.cpp src/screen.cpp src/setup_panel.cpp
    INCLUDE_DIRS include
    REQUIRES core files lcd
    PRIV_REQUIRES esp_timer faces fonts lvgl__lvgl)
