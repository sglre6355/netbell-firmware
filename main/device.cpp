#include "device.h"

#include <bootloader_random.h>
#include <esp_app_desc.h>
#include <esp_check.h>
#include <esp_mac.h>
#include <esp_random.h>
#include <esp_system.h>

#include <cstdint>
#include <cstdio>
#include <string_view>

namespace netbell {
namespace {

std::string last_digits_of_mac() {
    std::uint8_t mac[6];
    ESP_ERROR_CHECK(esp_read_mac(mac, ESP_MAC_WIFI_STA));
    char digits[5];
    std::snprintf(digits, sizeof digits, "%02x%02x", mac[4], mac[5]);
    return digits;
}

std::string random_password() {
    constexpr std::string_view kCharacters = "abcdefghjkmnpqrstuvwxyz23456789";  // none that look alike
    constexpr int kLength = 10;                                                 // about 50 bits
    std::string password;
    for (int i = 0; i < kLength; ++i) password += kCharacters[esp_random() % kCharacters.size()];
    return password;
}

// Shown on the LAN page
const char *restart_reason() {
    switch (esp_reset_reason()) {
        case ESP_RST_POWERON: return "電源投入";
        case ESP_RST_SW: return "再起動";  // an update or a factory reset
        case ESP_RST_PANIC: return "エラー";
        case ESP_RST_INT_WDT:
        case ESP_RST_TASK_WDT:
        case ESP_RST_WDT: return "応答なし";
        case ESP_RST_BROWNOUT: return "電圧低下";
        case ESP_RST_USB:
        case ESP_RST_EXT: return "外部リセット";
        default: return "不明";
    }
}

}  // namespace

bool restarted_after_crash() {
    switch (esp_reset_reason()) {
        case ESP_RST_PANIC:
        case ESP_RST_INT_WDT:
        case ESP_RST_TASK_WDT:
        case ESP_RST_WDT: return true;
        default: return false;
    }
}

Device describe_device() {
    Device device;
    device.default_identifier = last_digits_of_mac();
    bootloader_random_enable();
    device.new_lan_password = random_password();
    esp_fill_random(&device.alarm_revision_seed, sizeof device.alarm_revision_seed);
    bootloader_random_disable();
    device.version = esp_app_get_description()->version;
    device.restart_reason = restart_reason();
    return device;
}

}  // namespace netbell
