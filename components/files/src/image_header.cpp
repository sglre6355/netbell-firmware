#include "image_header.h"

#include <algorithm>
#include <array>

namespace netbell {
namespace {

constexpr std::array<std::uint8_t, 16> kPngStart = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n',
                                                    0,    0,   0,   13,  'I',  'H',  'D',  'R'};

int big_endian(std::span<const std::uint8_t> bytes) {
    int value = 0;
    for (const std::uint8_t byte : bytes) value = value << 8 | byte;
    return value;
}

// Goes from one segment to the next until the one with the size.
std::optional<FaceImage> read_jpeg_header(const Source &file, std::size_t offset, std::size_t size) {
    constexpr int kBaseline = 0xC0, kStartOfScan = 0xDA, kPrecision = 8;
    for (std::size_t position = 2; position + 4 <= size;) {
        std::array<std::uint8_t, 4> segment;
        if (!file.read(offset + position, segment) || segment[0] != 0xFF) return std::nullopt;
        const int marker = segment[1];
        if (marker == 0xFF) {  // a fill byte
            ++position;
            continue;
        }
        if (marker == kBaseline) {
            std::array<std::uint8_t, 6> frame;
            if (position + 4 + frame.size() > size || !file.read(offset + position + 4, frame)) return std::nullopt;
            const int components = frame[5];
            if (frame[0] != kPrecision || (components != 1 && components != 3)) return std::nullopt;
            return FaceImage{offset, size, false, big_endian(std::span(frame).subspan(3, 2)),
                             big_endian(std::span(frame).subspan(1, 2))};
        }
        // All other kinds of frames, such as progressive ones
        const bool other_frame = marker > kBaseline && marker <= 0xCF && marker != 0xC4 && marker != 0xCC;
        if (other_frame || marker == kStartOfScan) return std::nullopt;
        position += 2 + big_endian(std::span(segment).subspan(2, 2));
    }
    return std::nullopt;
}

}  // namespace

std::optional<FaceImage> read_image_header(const Source &file, std::size_t offset, std::size_t size) {
    std::array<std::uint8_t, 24> start;
    if (size < start.size() || !file.read(offset, start)) return std::nullopt;
    if (std::ranges::equal(std::span(start).first(kPngStart.size()), kPngStart)) {
        if (start[16] != 0 || start[17] != 0 || start[20] != 0 || start[21] != 0) return std::nullopt;
        return FaceImage{offset, size, true, big_endian(std::span(start).subspan(18, 2)),
                         big_endian(std::span(start).subspan(22, 2))};
    }
    if (start[0] == 0xFF && start[1] == 0xD8) return read_jpeg_header(file, offset, size);
    return std::nullopt;
}

}  // namespace netbell
