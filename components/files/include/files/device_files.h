#pragma once

#include <memory>

#include "core/ports.h"
#include "files/file_store.h"

namespace netbell {

class CoreTask;

// The files in the flash of the clock
class DeviceFiles : public Files {
public:
    // The storage is for the restarts after errors.
    DeviceFiles(Storage &storage, bool after_crash);
    ~DeviceFiles();

    FileStore &store() { return *store_; }

    // From here on, the core hears of every change.
    void report_to(CoreTask &core);

    bool reset_face() override;

    // Part of a factory reset. Has to come before the first use.
    static void erase();

private:
    const std::unique_ptr<Flash> flash_;
    const std::unique_ptr<FileStore> store_;
};

}  // namespace netbell
