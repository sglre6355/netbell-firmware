#pragma once

#include <functional>
#include <optional>
#include <string>

#include "core/ports.h"

namespace netbell {

// How an image arrived. This decides what it has to prove, docs/requirements.md.
enum class UpdatePath { Wifi, Ble };

// What the clock has to know about updates after a restart, even after one into another image.
class UpdateLog {
public:
    explicit UpdateLog(Storage &storage);

    // To be called at every start. Returns the path if the running image is on trial.
    std::optional<UpdatePath> start(bool on_trial, const std::string &running_version);

    // Make the trial recoverable before changing the boot partition.
    bool begin_trial(UpdatePath path, const std::string &version, const std::function<bool()> &select_image);
    void pass_trial(const std::string &running_version);

    bool has_failed(const std::string &version) const;

    // For the user, empty if there was no update yet
    std::string last_result() const;
    void set_last_result(const std::string &result);

private:
    bool add_failure(const std::string &version);

    Storage &storage_;
    std::optional<std::string> pending_failure_;  // set at startup if the history could not be saved
};

}  // namespace netbell
