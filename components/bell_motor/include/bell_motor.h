#pragma once

#include <cstdint>
#include <mutex>

#include "core/ports.h"
#include "io_expander.h"

struct esp_timer;

namespace netbell {

// The motor between the bells, docs/hardware.md. The LCD init has to be over before, because both use
// GPIO2.
class BellMotor : public Motor {
public:
    explicit BellMotor(IoExpander &expander);

    void start(int strength) override;
    void stop() override;

private:
    void end_burst();
    void cut_off();

    IoExpander &expander_;
    esp_timer *burst_timer_;
    esp_timer *cutoff_timer_;

    std::mutex mutex_;  // the timers have their own task
    std::int64_t started_ = 0;  // microseconds on the timer clock
    bool running_ = false;
    int running_duty_ = 0;
};

}  // namespace netbell
