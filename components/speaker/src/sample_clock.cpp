#include "sample_clock.h"

#include <driver/gptimer.h>
#include <esp_check.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include "pulse_modulator.h"

namespace netbell {
namespace {

// One tick for each bit. 78 words of 32 bits at 40 Mbit/s take 62.4 us.
constexpr int kTicksPerUs = PulseModulator::kBitRate / 1'000'000;
constexpr int kTicksPerSample = 32 * PulseModulator::kWordsPerSample;

bool on_alarm(gptimer_handle_t, const gptimer_alarm_event_data_t *, void *task) {
    BaseType_t woken = pdFALSE;
    vTaskNotifyGiveFromISR(static_cast<TaskHandle_t>(task), &woken);
    return woken;
}

}  // namespace

SampleClock::SampleClock() {
    gptimer_config_t config = {};
    config.clk_src = GPTIMER_CLK_SRC_DEFAULT;
    config.direction = GPTIMER_COUNT_UP;
    config.resolution_hz = PulseModulator::kBitRate;
    ESP_ERROR_CHECK(gptimer_new_timer(&config, &timer_));

    gptimer_alarm_config_t alarm = {};
    alarm.alarm_count = kTicksPerSample;
    alarm.flags.auto_reload_on_alarm = true;
    ESP_ERROR_CHECK(gptimer_set_alarm_action(timer_, &alarm));

    gptimer_event_callbacks_t callbacks = {};
    callbacks.on_alarm = on_alarm;
    ESP_ERROR_CHECK(gptimer_register_event_callbacks(timer_, &callbacks, xTaskGetCurrentTaskHandle()));
    ESP_ERROR_CHECK(gptimer_enable(timer_));
    ESP_ERROR_CHECK(gptimer_start(timer_));
    restart();
}

SampleClock::~SampleClock() {
    ESP_ERROR_CHECK(gptimer_stop(timer_));
    ESP_ERROR_CHECK(gptimer_disable(timer_));
    ESP_ERROR_CHECK(gptimer_del_timer(timer_));
    ulTaskNotifyTake(pdTRUE, 0);  // so that nothing of it is left for the next one
}

void SampleClock::restart(int delay) {
    start_us_ = esp_timer_get_time();
    samples_ = delay;
}

std::int64_t SampleClock::due() const {
    return (esp_timer_get_time() - start_us_) * kTicksPerUs / kTicksPerSample;
}

// The time decides, and the interrupt only wakes the task. So a lost interrupt or a delay does not add up.
void SampleClock::wait_for_next() {
    ++samples_;
    if (due() > samples_) return;
    do ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    while (due() < samples_ - 1);
}

}  // namespace netbell
