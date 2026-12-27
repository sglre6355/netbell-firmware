#pragma once

#include <expected>
#include <vector>

#include "core/core.h"
#include "core/ports.h"
#include "core/settings.h"

namespace netbell {

// The stored settings. What is missing or no longer valid has its default.
class SettingsStore {
public:
    SettingsStore(Storage &storage, const Device &device);

    const Settings &get() const { return settings_; }
    std::expected<void, Refusal> change(const Settings &next);

private:
    const char *find_mistake(const Settings &settings) const;  // the name of the field, or nullptr

    Storage &storage_;
    const std::vector<Face> &faces_;
    Settings settings_;
};

}  // namespace netbell
