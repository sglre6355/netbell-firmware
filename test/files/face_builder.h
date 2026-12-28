#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "files/face_file.h"

namespace netbell {

inline std::string to_text(const Bytes &bytes) { return {bytes.span().begin(), bytes.span().end()}; }

inline MemorySource source_of(const std::string &file) {
    return MemorySource({reinterpret_cast<const std::uint8_t *>(file.data()), file.size()});
}

// Only as much of an image as a check of its header looks at
inline std::string png(int width, int height) {
    std::string image("\x89PNG\r\n\x1a\n\0\0\0\rIHDR\0\0", 18);
    image += {static_cast<char>(width >> 8), static_cast<char>(width), 0, 0};
    image += {static_cast<char>(height >> 8), static_cast<char>(height)};
    return image + std::string(20, '\0');
}
inline std::string jpeg(int width, int height, char frame = '\xC0', char components = 3) {
    std::string image("\xFF\xD8\xFF\xE0\0\4ab\xFF", 9);  // a segment to skip
    image += frame;
    image += std::string("\0\x11\x08", 3);
    image += {static_cast<char>(height >> 8), static_cast<char>(height)};
    image += {static_cast<char>(width >> 8), static_cast<char>(width), components};
    return image + std::string(20, '\0');
}

struct FaceBuilder {
    std::string layers;
    std::vector<std::string> images = {};
    std::string name = "海";
    std::string more = {};  // fields of the description

    std::string build() const {
        std::string list, data;
        for (const std::string &image : images) {
            list += (list.empty() ? "" : ",") + ("{\"offset\":" + std::to_string(data.size())) +
                    ",\"size\":" + std::to_string(image.size()) + "}";
            data += image;
        }
        const std::string description =
            R"({"name":")" + name + R"(","images":[)" + list + R"(],"layers":[)" + layers + "]" + more + "}";
        return with_images(description, data);
    }

    // The CRC goes over everything, so the images are part of the description for make_face().
    static std::string with_images(const std::string &description, const std::string &data) {
        std::string file = to_text(make_face(description + data));
        for (int i = 0; i < 4; ++i) file[12 + i] = static_cast<char>(description.size() >> 8 * i);
        return with_crc(file);
    }
    static std::string with_crc(std::string file) {
        std::uint32_t crc = 0xFFFFFFFF;
        for (std::size_t i = 12; i < file.size(); ++i) {
            crc ^= static_cast<std::uint8_t>(file[i]);
            for (int bit = 0; bit < 8; ++bit) crc = crc >> 1 ^ (crc & 1 ? 0xEDB88320 : 0);
        }
        for (int i = 0; i < 4; ++i) file[8 + i] = static_cast<char>(~crc >> 8 * i);
        return file;
    }
};

}  // namespace netbell
