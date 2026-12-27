#pragma once

#include "core/ports.h"

namespace netbell {

// The chip keeps the time over a restart, but not over a power cut.
class SystemClock : public Clock {
public:
    Millis uptime() const override;
    std::optional<Seconds> utc() const override;
};

// Fetches the time after every new connection, and then every hour. The network stack and the default
// event loop must run.
void start_sntp();

}  // namespace netbell
