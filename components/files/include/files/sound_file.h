#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

#include "files/source.h"

// The uploaded sound: a WAV file with IMA ADPCM, docs/clock-faces.md
namespace netbell {

inline constexpr int kSoundSampleRate = 16'000;

struct SoundData {
    std::size_t offset, size;  // of the blocks in the file
};

// Empty if the file is not valid.
std::optional<SoundData> read_sound(const Source &file);

// Whether a file of this size may begin like this. Saves an upload that cannot become valid.
bool may_be_sound(std::string_view start, std::size_t size);

// Turns the blocks of a sound into samples, piece by piece.
class SoundDecoder {
public:
    explicit SoundDecoder(std::span<const std::uint8_t> blocks) : rest_(blocks) {}

    // Fills the block, with silence after the end. False once there is nothing left.
    bool fill(std::span<std::int16_t> samples);

private:
    void start_block();
    std::int16_t next_sample();

    std::span<const std::uint8_t> rest_;   // the blocks that have not started yet
    std::span<const std::uint8_t> block_;  // what is left of the present one
    bool first_ = false;                   // the first sample of a block is in its header
    bool upper_half_ = false;
    int value_ = 0;
    int step_ = 0;
};

}  // namespace netbell
