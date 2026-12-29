#include "pulse_modulator.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <complex>
#include <cstdlib>
#include <numbers>
#include <span>
#include <vector>

#include <doctest/doctest.h>

namespace netbell {
namespace {

constexpr int kWordsPerSample = PulseModulator::kWordsPerSample;

std::vector<std::uint32_t> modulate(const std::vector<std::int16_t> &samples) {
    std::vector<std::uint32_t> words(samples.size() * kWordsPerSample);
    PulseModulator().fill(samples, words);
    return words;
}

std::vector<std::int16_t> sine(double amplitude, int periods, int count) {
    std::vector<std::int16_t> samples(count);
    for (int i = 0; i < count; ++i) {
        samples[i] = std::lround(amplitude * std::sin(2 * std::numbers::pi * periods * i / count));
    }
    return samples;
}

// The amplitude of one frequency in values of which each stands for the same time
double amplitude(const std::vector<double> &values, int periods) {
    const std::complex<double> turn = std::polar(1.0, -2 * std::numbers::pi * periods / values.size());
    std::complex<double> position = 1;
    std::complex<double> sum = 0;
    for (const double value : values) {
        sum += position * value;
        position *= turn;
    }
    return 2 * std::abs(sum) / values.size();
}

// The mean of each word or pulse, where 1 is the full scale
std::vector<double> means_of_words(std::span<const std::uint32_t> words) {
    std::vector<double> means;
    for (const std::uint32_t word : words) means.push_back(std::popcount(word) / 16.0 - 1);
    return means;
}
std::vector<double> means_of_pulses(std::span<const std::uint32_t> words) {
    std::vector<double> means;
    for (const std::uint32_t word : words) {
        for (const int shift : {24, 16, 8, 0}) means.push_back(std::popcount(word >> shift & 0xFF) / 4.0 - 1);
    }
    return means;
}

TEST_CASE("silence is a regular pulse, also right after a sound") {
    for (const std::uint32_t word : modulate(std::vector<std::int16_t>(50))) CHECK(word == 0x0F0F0F0F);

    PulseModulator modulator;
    const std::vector<std::int16_t> sound = {5000, -12000, 333, 0};
    std::vector<std::uint32_t> words(sound.size() * kWordsPerSample);
    modulator.fill(sound, words);
    const std::vector<std::int16_t> silence(1);
    words.resize(kWordsPerSample);
    modulator.fill(silence, words);
    for (const std::uint32_t word : words) CHECK(word == 0x0F0F0F0F);
}

TEST_CASE("a tone comes out as loud as it is, with little noise") {
    constexpr int kSamples = 1600;  // 0.1 s, so that a period more is 10 Hz more
    for (const double level : {0.75, 0.01}) {
        auto samples = sine(level * 32768, 100, kSamples);
        const auto period = samples;
        samples.insert(samples.end(), period.begin(), period.end());
        const auto words = modulate(samples);
        const auto means = means_of_words(std::span(words).subspan(words.size() / 2));  // the start has a step
        CHECK(amplitude(means, 100) == doctest::Approx(level).epsilon(0.02));

        double noise = 0;
        for (int periods = 5; periods < 700; ++periods) {
            if (periods != 100) noise += std::pow(amplitude(means, periods), 2);
        }
        CHECK(std::sqrt(noise) < 1e-4);
    }
}

TEST_CASE("the number of edges stays the same up to a medium volume") {
    const auto words = modulate(sine(0.35 * 32768, 10, 160));
    for (const std::uint32_t word : words) CHECK(std::popcount(word ^ std::rotl(word, 1)) == 8);
}

TEST_CASE("little noise is left near the switching frequency of the amplifier") {
    auto means = means_of_pulses(modulate(sine(0.01 * 32768, 1, 16)));  // 1 ms, so a period more is 1 kHz more
    for (std::size_t i = 0; i < means.size(); ++i) {  // a window, or the far larger noise above 1 MHz leaks in
        means[i] *= 1 - std::cos(2 * std::numbers::pi * i / means.size());
    }
    double noise = 0;
    for (int periods = 230; periods < 270; ++periods) noise += std::pow(amplitude(means, periods), 2);
    CHECK(std::sqrt(noise) < 3e-3);
}

TEST_CASE("samples beyond the range of the pulses do no lasting harm") {
    std::vector<std::int16_t> samples(200);
    for (int i = 0; i < 100; ++i) samples[i] = i / 10 % 2 ? 32767 : -32768;
    const auto words = modulate(samples);
    for (std::size_t i = 102 * kWordsPerSample; i < words.size(); ++i) CHECK(words[i] == 0x0F0F0F0F);
}

}  // namespace
}  // namespace netbell
