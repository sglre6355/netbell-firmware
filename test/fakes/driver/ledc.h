#pragma once

#include <esp_timer.h>

using ledc_mode_t = int;
using ledc_timer_t = int;
using ledc_channel_t = int;
constexpr int LEDC_LOW_SPEED_MODE = 0;
constexpr int LEDC_TIMER_0 = 0;
constexpr int LEDC_CHANNEL_0 = 0;
constexpr int LEDC_TIMER_10_BIT = 10;
constexpr int LEDC_AUTO_CLK = 0;

struct ledc_timer_config_t {
    int speed_mode, timer_num, duty_resolution, freq_hz, clk_cfg;
};
struct ledc_channel_config_t {
    int speed_mode, channel, timer_sel, gpio_num, duty;
};

namespace fake {
inline ledc_timer_config_t pwm_timer;
inline ledc_channel_config_t pwm_channel;
inline int duty;
inline bool motor_enabled;
inline bool fail_duty;
inline bool timers_armed;
}  // namespace fake

inline int ledc_timer_config(const ledc_timer_config_t *timer) {
    fake::pwm_timer = *timer;
    return 0;
}
inline int ledc_channel_config(const ledc_channel_config_t *channel) {
    fake::pwm_channel = *channel;
    fake::duty = channel->duty;
    return 0;
}
inline int ledc_fade_func_install(int) { return 0; }
inline int ledc_set_duty_and_update(ledc_mode_t, ledc_channel_t, int duty, int) {
    if (fake::fail_duty || (duty && !fake::motor_enabled)) return -1;
    if (duty == 1024) {
        fake::timers_armed = fake::timers.at("bell_burst").delay == 10'000 &&
                             fake::timers.at("bell_cutoff").delay == 30'000'000;
    }
    fake::duty = duty;
    return 0;
}
