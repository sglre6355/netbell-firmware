#pragma once

#include <cstdint>
#include <span>

#include "core/ports.h"

namespace netbell {

inline constexpr int kSampleRate = 16'000;

struct Tone {
    int frequency;  // Hz, 0 for a pause
    int length_ms;
};

// One sound, turned into samples piece by piece
class ToneGenerator {
public:
    ToneGenerator(Sound sound, int volume);

    // Fills the block, with silence after the end. False once there is nothing left to play.
    bool fill(std::span<std::int16_t> block);

private:
    std::int16_t next_sample();

    std::span<const Tone> tones_;
    float amplitude_;
    int position_ = 0;  // samples since the start of the first tone in tones_
};

}  // namespace netbell
