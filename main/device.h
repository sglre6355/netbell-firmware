#pragma once

#include "core/core.h"

namespace netbell {

// Has to come before Wi-Fi and Bluetooth, because the random numbers use the same hardware.
Device describe_device();

}  // namespace netbell
