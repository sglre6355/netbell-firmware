#pragma once

#include <memory>
#include <vector>

#include "core_task.h"

struct ble_gatt_svc_def;

namespace netbell {

class FileStore;
class Updater;
class Wifi;

// The setup over BLE, described in docs/ble.md. It is open only in setup mode.
class BleSetup {
public:
    BleSetup(CoreTask &core, Wifi &wifi, Updater &updater, FileStore &files);
    ~BleSetup();

    // Matter runs the BLE stack and has to offer these services.
    const std::vector<ble_gatt_svc_def> &services() const;

    // Has to hear of every change. Returns at once.
    void update(const View &view);

private:
    class Impl;
    const std::unique_ptr<Impl> impl_;
};

}  // namespace netbell
