#include "wifi.h"

#include <esp_check.h>
#include <esp_event.h>
#include <esp_netif.h>
#include <esp_timer.h>
#include <esp_wifi.h>

#include <cstdint>
#include <cstring>
#include <string_view>
#include <utility>

namespace netbell {
namespace {

constexpr int kSignalPeriodMs = 10'000;
constexpr std::int64_t kAttemptUs = 30'000'000;
constexpr int kMaxFailures = 3;  // Matter tries again by itself

esp_timer_handle_t make_timer(const char *name, esp_timer_cb_t callback, void *wifi) {
    esp_timer_create_args_t args = {};
    args.name = name;
    args.callback = callback;
    args.arg = wifi;
    esp_timer_handle_t timer;
    ESP_ERROR_CHECK(esp_timer_create(&args, &timer));
    return timer;
}

wifi_config_t stored_config() {
    wifi_config_t config = {};
    ESP_ERROR_CHECK_WITHOUT_ABORT(esp_wifi_get_config(WIFI_IF_STA, &config));
    return config;
}

// False if the driver refuses the network, for example because of a password that is too short.
bool use(wifi_config_t config) {
    // Matter reconnects by itself after a disconnect, and the driver takes no network while it connects.
    esp_err_t error;
    int tries = 0;
    do {
        esp_wifi_disconnect();
        error = esp_wifi_set_config(WIFI_IF_STA, &config);
    } while (error == ESP_ERR_WIFI_STATE && ++tries < 10);
    if (config.sta.ssid[0] != 0) esp_wifi_connect();
    return error == ESP_OK;
}

std::string_view ssid_of(const wifi_ap_record_t &network) {
    const auto *text = reinterpret_cast<const char *>(network.ssid);
    return {text, strnlen(text, sizeof network.ssid)};
}

std::string_view ssid_of(const wifi_event_sta_disconnected_t &event) {
    if (event.ssid_len > sizeof event.ssid) return {};
    return {reinterpret_cast<const char *>(event.ssid), event.ssid_len};
}

std::string to_text(const esp_ip4_addr_t &address) {
    char text[16];
    return esp_ip4addr_ntoa(&address, text, sizeof text);
}

}  // namespace

struct Wifi::Attempt {
    ResultListener on_result;
    std::string ssid;
    wifi_config_t old_config;
    std::int64_t deadline;
    int failures = 0;
};

Wifi::Wifi(StatusListener on_status)
    : on_status_(std::move(on_status)),
      signal_timer_(make_timer("wifi_signal", [](void *self) { static_cast<Wifi *>(self)->read_signal(); }, this)),
      attempt_timer_(make_timer("wifi_attempt", [](void *self) { static_cast<Wifi *>(self)->check_timeout(); },
                                this)) {
    const esp_event_handler_t handler = [](void *self, esp_event_base_t base, std::int32_t id, void *data) {
        static_cast<Wifi *>(self)->on_event(base, id, data);
    };
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED, handler, this));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, handler, this));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_LOST_IP, handler, this));
    ESP_ERROR_CHECK(esp_timer_start_periodic(signal_timer_, kSignalPeriodMs * 1000));
}

Wifi::~Wifi() = default;

bool Wifi::has_network() { return stored_config().sta.ssid[0] != 0; }

void Wifi::connect(const std::string &ssid, const std::string &password, ResultListener on_result) {
    wifi_config_t config = {};
    ssid.copy(reinterpret_cast<char *>(config.sta.ssid), sizeof config.sta.ssid);
    password.copy(reinterpret_cast<char *>(config.sta.password), sizeof config.sta.password);
    // The strongest of several access points, as Matter does it
    config.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;
    config.sta.sort_method = WIFI_CONNECT_AP_BY_SIGNAL;

    {
        // A timeout or a disconnect from the last attempt must not restore its network
        // between setting up this attempt and asking the driver to connect.
        const std::lock_guard lock(mutex_);
        esp_timer_stop(attempt_timer_);
        const wifi_config_t old_config = attempt_ ? attempt_->old_config : stored_config();
        const auto deadline = esp_timer_get_time() + kAttemptUs;
        attempt_ = std::make_unique<Attempt>(std::move(on_result), ssid, old_config, deadline);
        if (esp_timer_start_once(attempt_timer_, kAttemptUs) == ESP_OK && use(config)) return;
        on_result = end_attempt(true);
    }
    on_result("");
}

void Wifi::on_event(esp_event_base_t base, std::int32_t id, void *data) {
    ResultListener result;
    std::string new_address;
    {
        const std::lock_guard lock(mutex_);
        if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
            wifi_ap_record_t network = {};
            if (esp_wifi_sta_get_ap_info(&network) != ESP_OK) return;
            if (attempt_ && ssid_of(network) != attempt_->ssid) return;
            status_ = {true, to_text(static_cast<ip_event_got_ip_t *>(data)->ip_info.ip), network.rssi};
            if (attempt_) {
                new_address = status_.address;
                result = end_attempt(false);
            }
        } else {
            status_ = {};
            // The disconnect from the old network is not a failure of the new one.
            if (attempt_ && base == WIFI_EVENT) {
                const auto &event = *static_cast<wifi_event_sta_disconnected_t *>(data);
                if (event.reason != WIFI_REASON_ASSOC_LEAVE && ssid_of(event) == attempt_->ssid &&
                    ++attempt_->failures >= kMaxFailures) {
                    result = end_attempt(true);
                }
            }
        }
        on_status_(status_);
    }
    if (result) result(new_address);
}

void Wifi::read_signal() {
    const std::lock_guard lock(mutex_);
    wifi_ap_record_t network;
    if (!status_.connected || esp_wifi_sta_get_ap_info(&network) != ESP_OK) return;
    status_.signal = network.rssi;
    on_status_(status_);
}

void Wifi::check_timeout() {
    ResultListener result;
    {
        const std::lock_guard lock(mutex_);
        // Stopping the timer cannot recall a callback already waiting for this lock.
        if (!attempt_ || esp_timer_get_time() < attempt_->deadline) return;
        result = end_attempt(true);
    }
    result("");
}

Wifi::ResultListener Wifi::end_attempt(bool restore) {
    auto attempt = std::move(attempt_);
    esp_timer_stop(attempt_timer_);
    if (restore) use(attempt->old_config);
    return std::move(attempt->on_result);
}

}  // namespace netbell
