#pragma once

#include <cstdint>
#include <map>

using esp_event_base_t = const char *;
using esp_event_handler_t = void (*)(void *, esp_event_base_t, std::int32_t, void *);
inline constexpr char WIFI_EVENT[] = "wifi";
inline constexpr char IP_EVENT[] = "ip";
constexpr int WIFI_EVENT_STA_DISCONNECTED = 1;
constexpr int IP_EVENT_STA_GOT_IP = 2;
constexpr int IP_EVENT_STA_LOST_IP = 3;

namespace fake {
struct Handler {
    esp_event_base_t base;
    esp_event_handler_t callback;
    void *arg;
};
inline std::map<int, Handler> events;
inline void emit(int id, void *data) {
    const auto &event = events.at(id);
    event.callback(event.arg, event.base, id, data);
}
}  // namespace fake

inline int esp_event_handler_register(esp_event_base_t base, int id, esp_event_handler_t callback, void *arg) {
    fake::events[id] = {base, callback, arg};
    return 0;
}
