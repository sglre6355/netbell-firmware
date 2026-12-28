#include <esp_jpeg_dec.h>
#include <esp_log.h>

#include <algorithm>
#include <cstdint>
#include <memory>

#include "picture.h"

namespace netbell {

// Espressif's decoder, because it is the fastest one for this chip. Its output has no gaps between the
// lines and has to start at a multiple of 16.
bool decode_jpeg(std::span<const std::uint8_t> jpeg, lv_draw_buf_t &picture) {
    jpeg_dec_config_t config = DEFAULT_JPEG_DEC_CONFIG();
    config.output_type = JPEG_PIXEL_FORMAT_RGB565_LE;
    jpeg_dec_handle_t handle = nullptr;
    if (jpeg_dec_open(&config, &handle) != JPEG_ERR_OK) return false;
    const std::unique_ptr<void, jpeg_error_t (*)(jpeg_dec_handle_t)> decoder(handle, jpeg_dec_close);

    jpeg_dec_io_t io = {};
    io.inbuf = const_cast<std::uint8_t *>(jpeg.data());
    io.inbuf_len = static_cast<int>(jpeg.size());
    jpeg_dec_header_info_t info;
    int size = 0;
    const std::uint32_t width = picture.header.w, height = picture.header.h;
    if (jpeg_dec_parse_header(handle, &io, &info) != JPEG_ERR_OK || info.width != width || info.height != height ||
        jpeg_dec_get_outbuf_len(handle, &size) != JPEG_ERR_OK) {
        return false;
    }
    const std::size_t line = width * sizeof(std::uint16_t);
    const bool fits = picture.header.stride == line && static_cast<std::size_t>(size) <= picture.data_size &&
                      reinterpret_cast<std::uintptr_t>(picture.data) % 16 == 0;
    if (fits) {
        io.outbuf = picture.data;
        return jpeg_dec_process(handle, &io) == JPEG_ERR_OK;
    }
    const std::unique_ptr<std::uint8_t, void (*)(void *)> pixels(
        static_cast<std::uint8_t *>(jpeg_calloc_align(size, 16)), jpeg_free_align);
    if (!pixels) return false;
    io.outbuf = pixels.get();
    if (jpeg_dec_process(handle, &io) != JPEG_ERR_OK) return false;
    for (std::uint32_t y = 0; y < height; ++y) {
        std::copy_n(pixels.get() + y * line, line, picture.data + y * picture.header.stride);
    }
    return true;
}

}  // namespace netbell
