#include "volume.h"

namespace netbell {

// The amplifier's gain is fixed at 18 dB, which is a factor of 8, and the resistors in front of it pass
// about 18 % of the difference between the two pins. Its 5 V supply then clips everything above about 100 %
// of the full scale (calculated), so 100 % volume stays below that. The square makes the steps of the volume
// sound more even.
float loudest_sample(int volume) {
    constexpr float kLoudest = 0.75f * 32767;
    return kLoudest * static_cast<float>(volume * volume) / 10'000;
}

void set_volume(std::span<std::int16_t> samples, int volume) {
    const float factor = loudest_sample(volume) / 32768;
    for (std::int16_t &sample : samples) sample = static_cast<std::int16_t>(static_cast<float>(sample) * factor);
}

}  // namespace netbell
