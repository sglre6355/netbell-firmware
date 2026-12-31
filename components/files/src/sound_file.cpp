#include "files/sound_file.h"

#include <algorithm>
#include <expected>

namespace netbell {
namespace {

constexpr std::size_t kBlockSize = 256;
constexpr std::size_t kBlockHeaderSize = 4;

constexpr std::uint32_t name(std::string_view text) {
    return text[0] | text[1] << 8 | text[2] << 16 | static_cast<std::uint32_t>(text[3]) << 24;
}

// The tables of the IMA ADPCM format
constexpr std::array<int, 89> kSteps = {
    7,     8,     9,     10,    11,    12,    13,    14,    16,    17,    19,    21,    23,    25,    28,
    31,    34,    37,    41,    45,    50,    55,    60,    66,    73,    80,    88,    97,    107,   118,
    130,   143,   157,   173,   190,   209,   230,   253,   279,   307,   337,   371,   408,   449,   494,
    544,   598,   658,   724,   796,   876,   963,   1060,  1166,  1282,  1411,  1552,  1707,  1878,  2066,
    2272,  2499,  2749,  3024,  3327,  3660,  4026,  4428,  4871,  5358,  5894,  6484,  7132,  7845,  8630,
    9493,  10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767};
constexpr std::array<int, 8> kStepChanges = {-1, -1, -1, -1, 2, 4, 6, 8};

bool has_right_format(const Source &file, std::size_t offset) {
    const auto format_and_channels = file.read_number(offset);
    const auto sample_rate = file.read_number(offset + 4);
    const auto block_size_and_bits = file.read_number(offset + 12);
    return format_and_channels == (0x0011 | 1 << 16) && sample_rate == kSoundSampleRate &&
           block_size_and_bits == (kBlockSize | 4 << 16);
}

enum class HeaderError { Invalid, Incomplete };

// During upload only the first sector is available. A long metadata chunk may put the format
// or data header in a later sector, so distinguish missing bytes from a malformed file.
std::expected<SoundData, HeaderError> inspect(const Source &file, std::size_t total) {
    constexpr auto invalid = std::unexpected(HeaderError::Invalid);
    constexpr auto incomplete = std::unexpected(HeaderError::Incomplete);
    if (total < 12 || file.read_number(0) != name("RIFF") || file.read_number(8) != name("WAVE") ||
        file.read_number(4) != total - 8) return invalid;

    bool have_format = false;
    for (std::size_t offset = 12; offset < total;) {
        if (total - offset < 8) return invalid;
        if (offset + 8 > file.size()) return incomplete;
        const auto chunk = file.read_number(offset);
        const auto size = file.read_number(offset + 4);
        offset += 8;
        if (!chunk || !size || *size > total - offset) return invalid;
        if (*chunk == name("fmt ")) {
            if (have_format || *size < 16) return invalid;
            if (offset + 16 > file.size()) return incomplete;
            if (!has_right_format(file, offset)) return invalid;
            have_format = true;
        }
        if (*chunk == name("data")) {
            // The last block may be incomplete.
            if (!have_format || *size <= kBlockHeaderSize) return invalid;
            return SoundData{offset, *size};
        }
        offset += *size + *size % 2;
    }
    return invalid;
}

}  // namespace

std::optional<SoundData> read_sound(const Source &file) {
    const auto header = inspect(file, file.size());
    if (!header) return std::nullopt;
    return *header;
}

bool may_be_sound(std::string_view start, std::size_t size) {
    const MemorySource source({reinterpret_cast<const std::uint8_t *>(start.data()), start.size()});
    const auto header = inspect(source, size);
    return header || header.error() == HeaderError::Incomplete;
}

bool SoundDecoder::fill(std::span<std::int16_t> samples) {
    if (block_.empty() && !first_ && rest_.size() <= kBlockHeaderSize) return false;
    std::ranges::generate(samples, [this] { return next_sample(); });
    return true;
}

void SoundDecoder::start_block() {
    block_ = rest_.first(std::min(kBlockSize, rest_.size()));
    rest_ = rest_.subspan(block_.size());
    value_ = static_cast<std::int16_t>(block_[0] | block_[1] << 8);
    step_ = std::min<int>(block_[2], kSteps.size() - 1);
    block_ = block_.subspan(kBlockHeaderSize);
    first_ = true;
}

std::int16_t SoundDecoder::next_sample() {
    if (block_.empty()) {
        if (rest_.size() <= kBlockHeaderSize) return 0;
        start_block();
    }
    if (first_) {
        first_ = false;
        return static_cast<std::int16_t>(value_);
    }
    const int code = upper_half_ ? block_[0] >> 4 : block_[0] & 15;
    if (upper_half_) block_ = block_.subspan(1);
    upper_half_ = !upper_half_;

    const int step = kSteps[step_];
    int change = step >> 3;
    if (code & 1) change += step >> 2;
    if (code & 2) change += step >> 1;
    if (code & 4) change += step;
    value_ = std::clamp(value_ + (code & 8 ? -change : change), -32768, 32767);
    step_ = std::clamp<int>(step_ + kStepChanges[code & 7], 0, kSteps.size() - 1);
    return static_cast<std::int16_t>(value_);
}

}  // namespace netbell
