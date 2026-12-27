#pragma once

#include <memory>

#include "core/ports.h"

namespace netbell {

// Starts Matter, which also starts Wi-Fi and the BLE stack, and keeps Wi-Fi connected.
class MatterNode {
public:
    // The storage keeps the pairing code.
    explicit MatterNode(Storage &storage);
    ~MatterNode();

private:
    class Impl;
    const std::unique_ptr<Impl> impl_;
};

}  // namespace netbell
