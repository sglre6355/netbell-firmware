idf_component_register(
    SRCS src/clock_face.cpp src/face_info.cpp src/jpeg_esp.cpp src/layers.cpp src/picture.cpp src/text_rows.cpp
    INCLUDE_DIRS include
    REQUIRES files lvgl__lvgl
    PRIV_REQUIRES espressif__esp_new_jpeg fonts)
