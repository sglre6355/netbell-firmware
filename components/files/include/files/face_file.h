#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "files/source.h"

// The file that describes a clock face, docs/clock-faces.md
namespace netbell {

inline constexpr int kDisplaySize = 480;  // in both directions

struct FaceImage {
    std::size_t offset, size;  // in the file
    bool is_png;               // otherwise a JPEG
    int width, height;
};

struct FaceLayer {
    enum class Type { Image, Animation, Ticks, Numerals, Hand, Circle, Text, Digits, Notes };
    enum class Shows { Time, Date, Hour, Minute, Second };

    Type type;
    int x = kDisplaySize / 2;
    int y = kDisplaySize / 2;
    int image = -1;  // -1: a hand is a line. The first one of an animation.
    int count = 0;   // of images or ticks
    int fps = 0;
    Shows shows = Shows::Time;
    int font = 0;
    int radius = 0, length = 0, width = 0;
    int pivot_x = 0, pivot_y = 0;
    std::uint32_t color = 0;  // 0xRRGGBB
};

struct FaceDescription {
    std::string name;
    std::vector<FaceImage> images;
    std::vector<FaceLayer> layers;
};

// Reads the description of a face and checks the whole file. Empty if the file is not valid.
std::optional<FaceDescription> read_face(const Source &file);

// Whether a file of this size may begin like this. Saves an upload that cannot become valid.
bool may_be_face(std::string_view start, std::size_t size);

// A file without images
Bytes make_face(std::string_view description);

// A valid face in memory
struct Face {
    Bytes file;
    FaceDescription description;

    std::span<const std::uint8_t> data(const FaceImage &image) const {
        return file.span().subspan(image.offset, image.size);
    }
};

}  // namespace netbell
