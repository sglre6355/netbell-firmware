#pragma once

#include <memory>
#include <vector>

#include "core/ports.h"

struct ble_gatt_svc_def;

namespace netbell {

// Starts Matter, which also starts Wi-Fi and the BLE stack, and keeps Wi-Fi connected.
class MatterNode {
public:
    // Starts all of that. The BLE stack offers the given services besides Matter's own. The storage keeps
    // the pairing code.
    MatterNode(Storage &storage, const std::vector<ble_gatt_svc_def> &services);
    ~MatterNode();

private:
    class Impl;
    const std::unique_ptr<Impl> impl_;
};

}  // namespace netbell
