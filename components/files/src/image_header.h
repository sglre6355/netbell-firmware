#pragma once

#include <optional>

#include "files/face_file.h"

namespace netbell {

// Reads kind and size of the image at this place of the file. Empty if it is neither a PNG nor a JPEG that
// the clock can decode.
std::optional<FaceImage> read_image_header(const Source &file, std::size_t offset, std::size_t size);

}  // namespace netbell
