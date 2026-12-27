#pragma once

#include <algorithm>
#include <optional>

#include "core/ports.h"

namespace netbell {

// Rings for a limited time, whatever started it.
class Bell {
public:
    static constexpr std::int64_t kLongestRing = 30;  // seconds

    explicit Bell(Motor &motor) : motor_(motor) {}

    bool ringing() const { return end_.has_value(); }

    // Replaces a ring that is going on.
    void ring(std::int64_t seconds, int strength, Millis now) {
        stop();
        seconds = std::clamp<std::int64_t>(seconds, 0, kLongestRing);
        if (seconds == 0) return;
        motor_.start(strength);
        end_ = now + seconds * 1000;
    }

    void stop() {
        if (!end_) return;
        motor_.stop();
        end_.reset();
    }

    void update(Millis now) {
        if (end_ && now >= *end_) stop();
    }

private:
    Motor &motor_;
    std::optional<Millis> end_;
};

}  // namespace netbell
