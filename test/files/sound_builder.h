#pragma once

#include <cstdint>
#include <string>

namespace netbell {

inline std::string number(std::uint32_t value, int bytes = 4) {
    std::string text;
    for (int i = 0; i < bytes; ++i) text += static_cast<char>(value >> 8 * i);
    return text;
}

inline std::string chunk(const std::string &name, const std::string &content) {
    return name + number(content.size()) + content + std::string(content.size() % 2, '\0');
}

inline std::string wav(const std::string &chunks) { return "RIFF" + number(chunks.size() + 4) + "WAVE" + chunks; }

inline std::string wav_format(int format = 0x11, int channels = 1, int rate = 16'000, int block = 256, int bits = 4) {
    return chunk("fmt ", number(format, 2) + number(channels, 2) + number(rate) + number(8110) + number(block, 2) +
                             number(bits, 2) + number(2, 2) + number(505, 2));
}

inline std::string sound_file(std::size_t size = 1000) {
    return wav(wav_format() + chunk("data", std::string(size, 'x')));
}

}  // namespace netbell
