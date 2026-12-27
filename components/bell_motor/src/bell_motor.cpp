#include "bell_motor.h"

#include <driver/ledc.h>
#include <esp_check.h>
#include <esp_timer.h>

namespace netbell {
namespace {

constexpr int kPwmPin = 2;
constexpr ledc_mode_t kMode = LEDC_LOW_SPEED_MODE;
constexpr ledc_timer_t kTimer = LEDC_TIMER_0;
constexpr ledc_channel_t kChannel = LEDC_CHANNEL_0;
constexpr int kFrequency = 500;  // Hz. Not much more, because the driver lets the motor coast.
constexpr int kFullDuty = 1 << 10;

// These have to be tuned on the hardware. At 20 % the motor should run at its original speed.
constexpr int kBurstMs = 80;
constexpr int kWeakestPercent = 15;
constexpr int kStrongestPercent = 40;

constexpr int kLongestRingMs = 30'000;

void set_duty(int duty) { ESP_ERROR_CHECK_WITHOUT_ABORT(ledc_set_duty_and_update(kMode, kChannel, duty, 0)); }

esp_timer_handle_t make_timer(const char *name, esp_timer_cb_t callback, void *motor) {
    esp_timer_create_args_t args = {};
    args.name = name;
    args.callback = callback;
    args.arg = motor;
    esp_timer_handle_t timer;
    ESP_ERROR_CHECK(esp_timer_create(&args, &timer));
    return timer;
}

}  // namespace

BellMotor::BellMotor(IoExpander &expander) : expander_(expander) {
    ledc_timer_config_t timer = {};
    timer.speed_mode = kMode;
    timer.timer_num = kTimer;
    timer.duty_resolution = LEDC_TIMER_10_BIT;
    timer.freq_hz = kFrequency;
    timer.clk_cfg = LEDC_AUTO_CLK;
    ESP_ERROR_CHECK(ledc_timer_config(&timer));

    ledc_channel_config_t channel = {};
    channel.speed_mode = kMode;
    channel.channel = kChannel;
    channel.timer_sel = kTimer;
    channel.gpio_num = kPwmPin;
    channel.duty = 0;
    ESP_ERROR_CHECK(ledc_channel_config(&channel));
    ESP_ERROR_CHECK(ledc_fade_func_install(0));  // ledc_set_duty_and_update() needs it

    burst_timer_ = make_timer("bell_burst", [](void *self) { static_cast<BellMotor *>(self)->end_burst(); }, this);
    cutoff_timer_ = make_timer("bell_cutoff", [](void *self) { static_cast<BellMotor *>(self)->cut_off(); }, this);
}

// Every start wakes the driver from standby, which also ends its lock after an overcurrent.
void BellMotor::start(int strength) {
    expander_.set(IoExpander::Pin::MotorEnable, true);

    const std::lock_guard lock(mutex_);
    const int percent_x100 = kWeakestPercent * 100 + (kStrongestPercent - kWeakestPercent) * strength;
    running_duty_ = kFullDuty * percent_x100 / 10'000;
    running_ = true;
    set_duty(kFullDuty);
    esp_timer_start_once(burst_timer_, kBurstMs * 1000);
    esp_timer_start_once(cutoff_timer_, kLongestRingMs * 1000);
}

void BellMotor::stop() {
    esp_timer_stop(burst_timer_);
    esp_timer_stop(cutoff_timer_);
    {
        const std::lock_guard lock(mutex_);
        running_ = false;
        set_duty(0);
    }
    expander_.set(IoExpander::Pin::MotorEnable, false);
}

void BellMotor::end_burst() {
    const std::lock_guard lock(mutex_);
    if (running_) set_duty(running_duty_);
}

// The core stops the bell in time. This only matters if it hangs.
void BellMotor::cut_off() {
    const std::lock_guard lock(mutex_);
    running_ = false;
    set_duty(0);
}

}  // namespace netbell
