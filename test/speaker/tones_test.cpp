#include "tones.h"
#include "volume.h"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <vector>

#include <doctest/doctest.h>

namespace netbell {
namespace {

std::vector<std::int16_t> samples_of(Sound sound, int volume) {
    ToneGenerator tones(sound, volume);
    std::vector<std::int16_t> samples;
    std::array<std::int16_t, 160> block;
    while (tones.fill(block)) samples.insert(samples.end(), block.begin(), block.end());
    return samples;
}

int loudest(const std::vector<std::int16_t> &samples) {
    int peak = 0;
    for (const int sample : samples) peak = std::max(peak, std::abs(sample));
    return peak;
}

TEST_CASE("every sound is short, limited in volume and free of clicks") {
    for (const Sound sound : {Sound::SetupStarted, Sound::Success, Sound::Failure}) {
        const auto samples = samples_of(sound, 100);
        CHECK(samples.size() > kSampleRate / 5);
        CHECK(samples.size() < kSampleRate);

        // The amplifier clips at about the full scale, so the loudest sample stays well below that.
        CHECK(loudest(samples) > 22'500);
        CHECK(loudest(samples) < 0.8 * 32767);

        CHECK(samples.front() == 0);
        CHECK(std::abs(samples.back()) < 500);
        int largest_step = 0;
        for (std::size_t i = 1; i < samples.size(); ++i) {
            largest_step = std::max(largest_step, std::abs(samples[i] - samples[i - 1]));
        }
        CHECK(largest_step < 16'000);  // the steepest part of the highest tone
    }
}

TEST_CASE("the volume goes down to silence") {
    int previous = 32767;
    for (const int volume : {100, 75, 50, 25, 10}) {
        const int peak = loudest(samples_of(Sound::Success, volume));
        CHECK(peak > 0);
        CHECK(peak < previous);
        previous = peak;
    }
    CHECK(loudest(samples_of(Sound::Success, 0)) == 0);
}

TEST_CASE("a file at full volume is not clipped by the amplifier either") {
    std::vector<std::int16_t> samples = {32767, -32768, 0, 100};
    set_volume(samples, 100);
    CHECK(samples[0] > 22'500);
    CHECK(samples[0] < 0.8 * 32767);
    CHECK(samples[1] > -0.8 * 32767);
    CHECK(samples[2] == 0);
    set_volume(samples, 0);
    CHECK(samples == std::vector<std::int16_t>(4, 0));
}

}  // namespace
}  // namespace netbell
