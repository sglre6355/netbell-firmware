#pragma once

#include <cstdint>

struct gptimer_t;

namespace netbell {

// Wakes the task that made it once for each sample, at the exact rate at which I2sSpeaker sends them.
class SampleClock {
public:
    SampleClock();
    ~SampleClock();
    SampleClock(const SampleClock &) = delete;
    SampleClock &operator=(const SampleClock &) = delete;

    // Counts from now on. The first sample is due after this many others.
    void restart(int delay = 0);

    // Returns at once if the task is late.
    void wait_for_next();

private:
    std::int64_t due() const;

    gptimer_t *timer_;
    std::int64_t start_us_;
    std::int64_t samples_;  // the number of the last one that was waited for
};

}  // namespace netbell
