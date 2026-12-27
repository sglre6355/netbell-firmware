#pragma once

#include <memory>
#include <vector>

#include "core_task.h"

struct ble_gatt_svc_def;

namespace netbell {

// The clock as a Matter device: a chime with one sound, the bell. Matter also starts Wi-Fi and the BLE
// stack, and keeps Wi-Fi connected.
class MatterNode {
public:
    // Starts all of that. The BLE stack offers the given services besides Matter's own. The storage keeps
    // the pairing code.
    MatterNode(CoreTask &core, Storage &storage, const std::vector<ble_gatt_svc_def> &services);
    ~MatterNode();

    // Has to hear of every change, because pairing is open in setup mode. Returns at once.
    void update(const View &view);

private:
    class Impl;
    const std::unique_ptr<Impl> impl_;
};

}  // namespace netbell
