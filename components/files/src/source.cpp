#include "files/source.h"

#include <algorithm>
#include <array>

namespace netbell {

std::optional<std::uint32_t> Source::read_number(std::size_t offset) const {
    std::array<std::uint8_t, 4> bytes;
    if (!read(offset, bytes)) return std::nullopt;
    return bytes[0] | bytes[1] << 8 | bytes[2] << 16 | static_cast<std::uint32_t>(bytes[3]) << 24;
}

bool MemorySource::do_read(std::size_t offset, std::span<std::uint8_t> buffer) const {
    std::ranges::copy(bytes_.subspan(offset, buffer.size()), buffer.begin());
    return true;
}

}  // namespace netbell
