#pragma once

#include <cstdint>
#include <span>

namespace netbell {

// Turns samples into a stream of bits whose mean is the sample: pulses at a fixed rate, whose width changes.
// The rounding of the widths moves to frequencies that nobody hears. Little of it may be left near 250 kHz,
// where the amplifier switches, because that could become audible again. So each pulse has its own width.
// Unlike the PDM converter of the ESP32-S3, this has no noise of its own while the samples are 0, see "Audio"
// in docs/hardware.md.
class PulseModulator {
public:
    static constexpr int kBitRate = 40'000'000;  // the rate at which the bits have to go out
    static constexpr int kPulsesPerWord = 4;
    static constexpr int kWordsPerSample = 78;

    // Each word goes out from its highest bit to its lowest. There have to be kWordsPerSample for each sample.
    void fill(std::span<const std::int16_t> samples, std::span<std::uint32_t> words);

private:
    int previous_ = 0;
    int error_ = 0;  // what the rounding of the last pulse took away, and of the one before
    int older_error_ = 0;
};

}  // namespace netbell
