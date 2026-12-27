#include "tones.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace netbell {
namespace {

constexpr Tone kSetupStarted[] = {{784, 120}, {1047, 120}, {1319, 200}};  // G5 C6 E6
constexpr Tone kSuccess[] = {{1047, 120}, {1568, 260}};                   // C6 G6
constexpr Tone kFailure[] = {{440, 180}, {0, 60}, {330, 360}};            // A4 E4

// The amplifier's gain is fixed at 18 dB, which is a factor of 8. Its 5 V supply clips everything above
// about 38 % of the full scale (calculated), so 100 % volume stays below that.
constexpr float kLoudest = 0.3f * 32767;

constexpr int kRampSamples = kSampleRate / 200;  // 5 ms at both ends of a tone, against clicks

std::span<const Tone> tones_of(Sound sound) {
    switch (sound) {
        case Sound::SetupStarted: return kSetupStarted;
        case Sound::Success: return kSuccess;
        case Sound::Failure: return kFailure;
    }
    return {};
}

}  // namespace

// The square makes the steps of the volume sound more even.
ToneGenerator::ToneGenerator(Sound sound, int volume)
    : tones_(tones_of(sound)), amplitude_(kLoudest * static_cast<float>(volume * volume) / 10'000) {}

bool ToneGenerator::fill(std::span<std::int16_t> block) {
    if (tones_.empty()) return false;
    std::ranges::generate(block, [this] { return next_sample(); });
    return true;
}

std::int16_t ToneGenerator::next_sample() {
    if (tones_.empty()) return 0;
    const Tone tone = tones_.front();
    const int length = tone.length_ms * kSampleRate / 1000;

    const int to_edge = std::min(position_, length - position_);
    const float ramp = std::min(1.0f, static_cast<float>(to_edge) / kRampSamples);
    const float phase = static_cast<float>(position_ * tone.frequency % kSampleRate) / kSampleRate;
    const float sample = amplitude_ * ramp * std::sin(2 * std::numbers::pi_v<float> * phase);

    if (++position_ == length) {
        tones_ = tones_.subspan(1);
        position_ = 0;
    }
    return static_cast<std::int16_t>(sample);
}

}  // namespace netbell
