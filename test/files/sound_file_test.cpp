#include "files/sound_file.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <vector>

#include "face_builder.h"
#include "sound_builder.h"

namespace netbell {
namespace {

std::optional<SoundData> read(const std::string &file) { return read_sound(source_of(file)); }

std::vector<std::int16_t> decode(const std::string &blocks, std::size_t piece) {
    SoundDecoder decoder({reinterpret_cast<const std::uint8_t *>(blocks.data()), blocks.size()});
    std::vector<std::int16_t> samples;
    std::vector<std::int16_t> buffer(piece);
    while (decoder.fill(buffer)) samples.insert(samples.end(), buffer.begin(), buffer.end());
    return samples;
}

TEST_CASE("a sound is a WAV file of one kind, with other parts in any place") {
    const std::string data = chunk("data", std::string(1000, 'x'));
    const auto sound =
        read(wav(chunk("LIST", "odd") + wav_format() + chunk("fact", "1234") + data + chunk("tail", "x")));
    REQUIRE(sound);
    CHECK(sound->size == 1000);
    CHECK_FALSE(read(wav(data + wav_format())));
    CHECK_FALSE(read(wav(wav_format())));
    CHECK_FALSE(read(wav(wav_format() + chunk("data", "1234"))));
    CHECK_FALSE(read(wav(wav_format(1) + data)));
    CHECK_FALSE(read(wav(wav_format(0x11, 2) + data)));
    CHECK_FALSE(read(wav(wav_format(0x11, 1, 44'100) + data)));
    CHECK_FALSE(read(wav(wav_format(0x11, 1, 16'000, 512) + data)));
    CHECK_FALSE(read(wav(wav_format(0x11, 1, 16'000, 256, 3) + data)));
}

TEST_CASE("a sound that is cut off or has wrong sizes is refused") {
    const std::string file = sound_file();
    REQUIRE(read(file));
    for (std::size_t i = 0; i < file.size(); ++i) CHECK_FALSE(read(file.substr(0, i)));
    CHECK_FALSE(read(file + "x"));
    std::string changed = file;
    changed.replace(16, 4, number(0xFFFFFFF0));
    CHECK_FALSE(read(changed));
}

TEST_CASE("the first sample of a block is in its header, and a wrong step does no harm") {
    const std::string block = number(1000, 2) + std::string("\0\0", 2) + std::string(4, '\0');
    const auto samples = decode(block, 9);
    REQUIRE(samples.size() == 9);
    CHECK(samples == std::vector<std::int16_t>(9, 1000));
    decode(number(0, 2) + "\xFF" + std::string(253, '\x77'), 505);  // the sanitizers watch
}

TEST_CASE("the size of the pieces makes no difference, and the end is silent") {
    std::string blocks;
    for (int i = 0; i < 700; ++i) blocks += static_cast<char>(i * 37);
    auto whole = decode(blocks, 505 + 505 + 1 + 2 * (700 - 512 - 4));
    auto pieces = decode(blocks, 160);
    REQUIRE(pieces.size() >= whole.size());
    CHECK(std::equal(whole.begin(), whole.end(), pieces.begin()));
    CHECK(std::all_of(pieces.begin() + static_cast<long>(whole.size()), pieces.end(), [](int x) { return x == 0; }));
}

}  // namespace
}  // namespace netbell
