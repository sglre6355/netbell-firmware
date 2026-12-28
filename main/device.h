#pragma once

#include "core/core.h"

namespace netbell {

// Has to come before Wi-Fi and Bluetooth, because the random numbers use the same hardware.
Device describe_device();

// Whether an error or a hang has caused the last restart
bool restarted_after_crash();

}  // namespace netbell
