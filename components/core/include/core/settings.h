#pragma once

#include <string>

namespace netbell {

// The settings and their limits are described in docs/requirements.md. The Wi-Fi network is not one
// of them, because only ESP-IDF's Wi-Fi driver stores it.
struct Settings {
    std::string identifier;  // the default depends on the device
    std::string time_zone = "JST-9";
    int volume = 50;         // not tuned on the hardware yet
    int bell_strength = 20;  // not tuned on the hardware yet
    int brightness = 100;    // of the display
    std::string mqtt_host;   // empty: MQTT stays off
    int mqtt_port = 8883;
    std::string mqtt_user;
    std::string mqtt_password;
    std::string update_url;    // empty: no automatic updates
    std::string lan_password;  // the default is random

    bool operator==(const Settings &) const = default;
};

// All settings, for everything that treats them alike: checks, storage and clients.
struct TextSetting {
    const char *name;
    std::string Settings::*value;
    int max_length;
    bool secret = false;  // clients can change it, but not read it
};
struct NumberSetting {
    const char *name;
    int Settings::*value;
    int min, max;
};
inline constexpr TextSetting kTextSettings[] = {
    {"identifier", &Settings::identifier, 20},
    {"time_zone", &Settings::time_zone, 64},
    {"mqtt_host", &Settings::mqtt_host, 128},
    {"mqtt_user", &Settings::mqtt_user, 128},
    {"mqtt_password", &Settings::mqtt_password, 256, true},
    {"update_url", &Settings::update_url, 256},
    {"lan_password", &Settings::lan_password, 64, true},
};
inline constexpr NumberSetting kNumberSettings[] = {
    {"volume", &Settings::volume, 0, 100},
    {"bell_strength", &Settings::bell_strength, 0, 100},
    {"brightness", &Settings::brightness, 0, 100},
    {"mqtt_port", &Settings::mqtt_port, 1, 65535},
};

}  // namespace netbell
