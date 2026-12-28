#pragma once

#include <memory>

#include "files/face_file.h"
#include "lvgl.h"

namespace netbell {

struct DeletePicture {
    void operator()(lv_draw_buf_t *picture) const { lv_draw_buf_destroy(picture); }
};
// A decoded image. Empty if it could not be decoded or there was not enough memory.
using Picture = std::unique_ptr<lv_draw_buf_t, DeletePicture>;

Picture make_picture(int width, int height, lv_color_format_t format);

// Pixels of a JPEG have 16 bits, those of a PNG 32.
Picture decode(const Face &face, const FaceImage &image);

// Decodes a JPEG into a picture of its size with 16 bits for each pixel.
bool decode_jpeg(std::span<const std::uint8_t> jpeg, lv_draw_buf_t &picture);

}  // namespace netbell
