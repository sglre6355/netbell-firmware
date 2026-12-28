#include "picture.h"

#include <cstdint>
#include <utility>

#include "src/draw/lv_draw_buf_private.h"
// The part of the library for C++ is not compatible with LVGL.
#define LODEPNG_NO_COMPILE_CPP
#include "src/libs/lodepng/lodepng.h"

namespace netbell {
namespace {

constexpr std::size_t kAlignment = 16;

Picture decode_png(std::span<const std::uint8_t> png, const FaceImage &image) {
    // LVGL's version of this library returns one of LVGL's pictures, even after some errors.
    unsigned char *result = nullptr;
    unsigned width, height;
    const unsigned error = lodepng_decode32(&result, &width, &height, png.data(), png.size());
    Picture picture(reinterpret_cast<lv_draw_buf_t *>(result));
    if (error != 0 || !picture || static_cast<int>(width) != image.width || static_cast<int>(height) != image.height) {
        return nullptr;
    }

    // The library puts red first, LVGL blue.
    for (unsigned y = 0; y < height; ++y) {
        auto *pixel = static_cast<lv_color32_t *>(lv_draw_buf_goto_xy(picture.get(), 0, y));
        for (unsigned x = 0; x < width; ++x) std::swap(pixel[x].red, pixel[x].blue);
    }
    return picture;
}

// Like LVGL's own, but the pixels start where the decoder for JPEGs wants them. LVGL's option for this is no
// help, because LVGL then also refuses frame buffers that start elsewhere.
const lv_draw_buf_handlers_t *aligned_memory() {
    static const lv_draw_buf_handlers_t handlers = [] {
        lv_draw_buf_handlers_t result = *lv_draw_buf_get_handlers();
        result.buf_malloc_cb = [](std::size_t size, lv_color_format_t) { return lv_malloc(size + kAlignment - 1); };
        result.align_pointer_cb = [](void *memory, lv_color_format_t) {
            const auto address = reinterpret_cast<std::uintptr_t>(memory);
            return reinterpret_cast<void *>((address + kAlignment - 1) / kAlignment * kAlignment);
        };
        return result;
    }();
    return &handlers;
}

}  // namespace

Picture make_picture(int width, int height, lv_color_format_t format) {
    return Picture(lv_draw_buf_create_ex(aligned_memory(), width, height, format, LV_STRIDE_AUTO));
}

Picture decode(const Face &face, const FaceImage &image) {
    if (image.is_png) return decode_png(face.data(image), image);
    Picture picture = make_picture(image.width, image.height, LV_COLOR_FORMAT_RGB565);
    if (!picture || !decode_jpeg(face.data(image), *picture)) return nullptr;
    return picture;
}

}  // namespace netbell
