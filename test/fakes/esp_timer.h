#pragma once

#include <cstdint>
#include <map>
#include <string>

using esp_timer_cb_t = void (*)(void *);
struct esp_timer_create_args_t {
    esp_timer_cb_t callback;
    void *arg;
    const char *name;
};
struct esp_timer {
    esp_timer_create_args_t args;
    std::int64_t delay = 0;
    bool fail_start = false;

    // A callback can already be waiting when a task stops or replaces the timer.
    void fire() const { args.callback(args.arg); }
};
using esp_timer_handle_t = esp_timer *;

namespace fake {
inline std::map<std::string, esp_timer> timers;
inline std::int64_t now_us = 0;
}  // namespace fake

inline std::int64_t esp_timer_get_time() { return fake::now_us; }
inline int esp_timer_create(const esp_timer_create_args_t *args, esp_timer_handle_t *out) {
    *out = &fake::timers[args->name];
    **out = {*args};
    return 0;
}
inline int esp_timer_start_once(esp_timer_handle_t timer, std::int64_t delay) {
    if (timer->delay || timer->fail_start) return -1;
    timer->delay = delay;
    return 0;
}
inline int esp_timer_start_periodic(esp_timer_handle_t timer, std::int64_t delay) {
    return esp_timer_start_once(timer, delay);
}
inline int esp_timer_stop(esp_timer_handle_t timer) {
    timer->delay = 0;
    return 0;
}
