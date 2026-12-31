// Check finished uploads on a PC with the same parsers the clock uses.
#include <fstream>
#include <iostream>
#include <vector>

#include "files/file_store.h"

namespace {

bool check(const char *path) {
    using namespace netbell;
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    if (!input) {
        std::cerr << path << ": cannot open file\n";
        return false;
    }
    const std::streamoff size = input.tellg();
    if (size <= 0 || size > static_cast<std::streamoff>(kMaxFaceSize)) {
        std::cerr << path << ": empty or too large\n";
        return false;
    }
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
    if (!input.seekg(0).read(reinterpret_cast<char *>(bytes.data()), size)) {
        std::cerr << path << ": cannot read file\n";
        return false;
    }
    const MemorySource file(bytes);
    if (const auto face = read_face(file)) {
        std::cout << path << ": " << face->name << " (" << face->layers.size() << " layers, "
                  << face->images.size() << " images, " << size << " bytes)\n";
        return true;
    }
    if (const auto sound = read_sound(file)) {
        if (bytes.size() > kMaxSoundSize) {
            std::cerr << path << ": sound exceeds " << kMaxSoundSize << " bytes\n";
            return false;
        }
        std::cout << path << ": IMA ADPCM, " << kSoundSampleRate << " Hz, " << sound->size << " audio bytes\n";
        return true;
    }
    std::cerr << path << ": invalid face or sound, see docs/clock-faces.md\n";
    return false;
}

}  // namespace

int main(int argc, char **argv) {
    if (argc < 2) {
        std::cerr << "Usage: check_file FILE...\n";
        return 2;
    }
    bool ok = true;
    for (int i = 1; i < argc; ++i) {
        if (!check(argv[i])) ok = false;
    }
    return ok ? 0 : 1;
}
