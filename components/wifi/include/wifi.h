#pragma once

#include <functional>
#include <memory>
#include <mutex>
#include <string>

#include "core/core.h"

struct esp_timer;

namespace netbell {

// Watches Wi-Fi and moves it to another network. Matter starts it and keeps it connected. The network is
// stored only in ESP-IDF's Wi-Fi driver.
//
// All callbacks have to return at once. They come from tasks of ESP-IDF.
class Wifi {
public:
    using StatusListener = std::function<void(const WifiStatus &)>;
    using ResultListener = std::function<void(const std::string &address)>;

    // The default event loop must run.
    explicit Wifi(StatusListener on_status);
    ~Wifi();

    // The rest needs Wi-Fi to be started.
    static bool has_network();

    // Reports the clock's new address within half a minute, or an empty text if it does not work. Then the
    // network from before comes back. A second call replaces the first one, which reports nothing.
    void connect(const std::string &ssid, const std::string &password, ResultListener on_result);

private:
    struct Attempt;

    void on_event(const char *event_base, std::int32_t id, void *data);
    void read_signal();
    void check_timeout();
    ResultListener end_attempt(bool restore);  // with mutex_ held, call the listener after releasing it

    const StatusListener on_status_;
    esp_timer *signal_timer_;
    esp_timer *attempt_timer_;

    std::mutex mutex_;  // for the rest
    WifiStatus status_;
    std::unique_ptr<Attempt> attempt_;
};

}  // namespace netbell
