#include "pulse_modulator.h"

#include <algorithm>

namespace netbell {
namespace {

constexpr int kLevels = 32 / PulseModulator::kPulsesPerWord;  // a pulse with this many ones is the full scale
constexpr int kOne = 1 << 20;                                 // one level
constexpr int kMiddle = kLevels / 2 * kOne;
constexpr int kPerSample = kMiddle / 32768;
constexpr int kPulsesPerSample = PulseModulator::kPulsesPerWord * PulseModulator::kWordsPerSample;

// The feedback adds up to 1.5 levels, so the pulses still fit up to here.
constexpr int kLoudest = 32768 * 3 / 4;

}  // namespace

void PulseModulator::fill(std::span<const std::int16_t> samples, std::span<std::uint32_t> words) {
    std::uint32_t *word = words.data();
    int previous = previous_;
    int error = error_;
    int older_error = older_error_;
    for (const int unlimited : samples) {
        const int sample = std::clamp(unlimited, -kLoudest, kLoudest);
        if (sample == 0 && previous == 0) error = older_error = 0;  // silence is always the same word
        int target = kMiddle + previous * kPerSample;
        const int step = (sample - previous) * kPerSample / kPulsesPerSample;
        for (int i = 0; i < kWordsPerSample; ++i) {
            std::uint32_t pulses = 0;
#pragma GCC unroll 4
            for (int pulse = 0; pulse < kPulsesPerWord; ++pulse) {
                const int wanted = target + 2 * error - older_error;
                const int ones = (wanted + kOne / 2) >> 20;
                older_error = error;
                error = wanted - ones * kOne;
                pulses = pulses << kLevels | ((1u << ones) - 1);
                target += step;
            }
            *word++ = pulses;
        }
        previous = sample;
    }
    previous_ = previous;
    error_ = error;
    older_error_ = older_error;
}

}  // namespace netbell
