#pragma once

#include <cstdint>
#include <functional>

#include "core/ports.h"

namespace netbell {

// Text values in the NVS partition. Any task may use it.
class NvsStorage : public Storage {
public:
    enum class Area {
        User,       // erased by a factory reset, like everything that other components keep in NVS
        Permanent,  // survives a factory reset
    };

    explicit NvsStorage(Area area);

    // Keys have up to 15 characters.
    std::optional<std::string> load(const std::string &key) override;
    bool save(const std::string &key, const std::string &value) override;
    bool erase(const std::string &key) override;

private:
    std::uint32_t handle_;
};

// Has to come before everything that uses NVS. After factory_reset() this erases it, and first calls the
// function, which erases everything else.
void start_storage(const std::function<void()> &erase_rest);

// Other components write to NVS at any time, so it is erased after the restart, before they start.
class FactoryReset : public System {
public:
    void factory_reset() override;
};

}  // namespace netbell
