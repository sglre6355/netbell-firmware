#pragma once

#include <cstdint>
#include <optional>

constexpr int WIFI_IF_STA = 0;
constexpr int WIFI_ALL_CHANNEL_SCAN = 1;
constexpr int WIFI_CONNECT_AP_BY_SIGNAL = 2;
constexpr int ESP_ERR_WIFI_STATE = 3;
constexpr int WIFI_REASON_ASSOC_LEAVE = 8;

struct wifi_config_t {
    struct {
        std::uint8_t ssid[32], password[64];
        int scan_method, sort_method;
    } sta;
};
struct wifi_ap_record_t {
    std::uint8_t ssid[33];
    int rssi;
};
struct wifi_event_sta_disconnected_t {
    std::uint8_t ssid[32];
    std::uint8_t ssid_len;
    int reason;
};

namespace fake {
inline wifi_config_t network;
inline std::optional<wifi_ap_record_t> access_point;
}  // namespace fake

inline int esp_wifi_get_config(int, wifi_config_t *out) {
    *out = fake::network;
    return 0;
}
inline int esp_wifi_set_config(int, const wifi_config_t *config) {
    fake::network = *config;
    return 0;
}
inline int esp_wifi_sta_get_ap_info(wifi_ap_record_t *out) {
    if (!fake::access_point) return -1;
    *out = *fake::access_point;
    return 0;
}
inline int esp_wifi_connect() { return 0; }
inline int esp_wifi_disconnect() {
    fake::access_point.reset();
    return 0;
}
