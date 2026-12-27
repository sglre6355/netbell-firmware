#pragma once

#include <string>

namespace netbell {

// The name of the clock in the local network, such as netbell-1a2b for http://netbell-1a2b.local. The
// main mDNS name belongs to Matter, so this is a second one, a delegated host.
class HostName {
public:
    // The network stack must run, but Matter must not have started yet.
    HostName();

    void set(const std::string &name, const std::string &address);

private:
    std::string name_;  // empty before the first call of set()
};

}  // namespace netbell
