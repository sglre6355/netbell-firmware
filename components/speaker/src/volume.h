#pragma once

#include <cstdint>
#include <span>

namespace netbell {

// The largest sample at this volume, 0 to 100 %. No sound may go above that at 100 %.
float loudest_sample(int volume);

// Makes the samples of a file, which use the full range, as loud as the volume says.
void set_volume(std::span<std::int16_t> samples, int volume);

}  // namespace netbell
