#include "settings_store.h"

#include <algorithm>

#include "core/time_zone.h"
#include "text.h"

namespace netbell {
namespace {

bool all_of(const std::string &text, bool (*fits)(char)) { return std::ranges::all_of(text, fits); }

bool is_digit(char c) { return c >= '0' && c <= '9'; }
bool is_lowercase(char c) { return c >= 'a' && c <= 'z'; }
bool is_uppercase(char c) { return c >= 'A' && c <= 'Z'; }

bool is_identifier(const std::string &text) {
    return !text.empty() && all_of(text, [](char c) { return is_lowercase(c) || is_digit(c) || c == '-'; });
}

bool is_host(const std::string &text) {
    return all_of(text, [](char c) {
        return is_lowercase(c) || is_uppercase(c) || is_digit(c) || c == '-' || c == '.';
    });
}

bool is_https_address(const std::string &text) {
    constexpr std::string_view kScheme = "https://";
    return text.starts_with(kScheme) && text.size() > kScheme.size() && text[kScheme.size()] != '/' &&
           !text.contains(' ');
}

}  // namespace

SettingsStore::SettingsStore(Storage &storage, const Device &device)
    : storage_(storage), faces_(device.faces) {
    settings_.identifier = device.default_identifier;
    settings_.face = faces_.front().id;
    settings_.lan_password = device.new_lan_password;

    // Every stored value counts on its own, so that one that is no longer valid harms no other.
    const auto accept = [&](auto Settings::*value, auto stored) {
        Settings next = settings_;
        next.*value = std::move(stored);
        if (!find_mistake(next)) settings_ = std::move(next);
    };
    for (const TextSetting &setting : kTextSettings) {
        if (auto text = storage_.load(setting.name)) accept(setting.value, std::move(*text));
    }
    for (const NumberSetting &setting : kNumberSettings) {
        const auto number = parse_integer(storage_.load(setting.name).value_or(""));
        if (number) accept(setting.value, static_cast<int>(*number));
    }
    if (!storage_.load("lan_password")) storage_.save("lan_password", settings_.lan_password);
}

std::expected<void, Refusal> SettingsStore::change(const Settings &next) {
    if (const char *field = find_mistake(next)) return std::unexpected(Refusal{field});
    for (const TextSetting &setting : kTextSettings) {
        const std::string &value = next.*setting.value;
        if (value == settings_.*setting.value) continue;
        if (!storage_.save(setting.name, value)) return std::unexpected(Refusal{"storage"});
        settings_.*setting.value = value;
    }
    for (const NumberSetting &setting : kNumberSettings) {
        const int value = next.*setting.value;
        if (value == settings_.*setting.value) continue;
        if (!storage_.save(setting.name, std::to_string(value))) return std::unexpected(Refusal{"storage"});
        settings_.*setting.value = value;
    }
    return {};
}

const char *SettingsStore::find_mistake(const Settings &settings) const {
    for (const TextSetting &setting : kTextSettings) {
        const auto length = count_characters(settings.*setting.value);
        if (!length || *length > setting.max_length) return setting.name;
    }
    for (const NumberSetting &setting : kNumberSettings) {
        const int value = settings.*setting.value;
        if (value < setting.min || value > setting.max) return setting.name;
    }
    if (!is_identifier(settings.identifier)) return "identifier";
    if (!TimeZone::parse(settings.time_zone)) return "time_zone";
    if (std::ranges::find(faces_, settings.face, &Face::id) == faces_.end()) return "face";
    if (!is_host(settings.mqtt_host)) return "mqtt_host";
    if (!settings.update_url.empty() && !is_https_address(settings.update_url)) return "update_url";
    if (settings.lan_password.empty()) return "lan_password";
    return nullptr;
}

}  // namespace netbell
