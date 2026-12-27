#pragma once

#include <optional>

namespace netbell {

// The state of a switch that is read every 20 ms. A new state counts after three equal readings, only
// the first reading counts at once.
class Debounced {
public:
    // True if the state has changed
    bool update(bool reading) {
        if (!state_) state_ = reading;
        if (reading == *state_) {
            different_ = 0;
            return false;
        }
        if (++different_ < 3) return false;
        state_ = reading;
        different_ = 0;
        return true;
    }

    bool state() const { return state_.value_or(false); }

private:
    std::optional<bool> state_;
    int different_ = 0;
};

}  // namespace netbell
