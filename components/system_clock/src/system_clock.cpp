#include "system_clock.h"

#include <esp_check.h>
#include <esp_event.h>
#include <esp_netif.h>
#include <esp_netif_sntp.h>
#include <esp_timer.h>

#include <cstdint>
#include <ctime>

namespace netbell {
namespace {

// After a power cut the clock starts at 1970. It cannot be earlier than this firmware.
constexpr std::time_t kEarliest = 1'767'225'600;  // 2026-01-01

}  // namespace

Millis SystemClock::uptime() const { return esp_timer_get_time() / 1000; }

std::optional<Seconds> SystemClock::utc() const {
    const std::time_t now = std::time(nullptr);
    if (now < kEarliest) return std::nullopt;
    return now;
}

void start_sntp() {
    const esp_sntp_config_t config = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
    ESP_ERROR_CHECK(esp_netif_sntp_init(&config));

    // After a power cut, SNTP starts long before Wi-Fi is back, and then waits longer after every try.
    const esp_event_handler_t restart = [](void *, esp_event_base_t, std::int32_t, void *) { esp_netif_sntp_start(); };
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, restart, nullptr));
}

}  // namespace netbell
