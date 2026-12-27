#pragma once

#include <string>
#include <string_view>

#include "core/core.h"

namespace netbell {

// Carries out a request of a client and returns the answer. Both are JSON, as described in docs/ble.md.
// The LAN page and the BLE setup service only differ in how they carry them.
std::string answer(Core &core, std::string_view request);

}  // namespace netbell
