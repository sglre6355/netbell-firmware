#include "display.h"

#include <esp_check.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <algorithm>
#include <cstdint>
#include <utility>

#include "lvgl.h"
#include "screen.h"

namespace netbell {
namespace {

constexpr int kPriority = 2;  // below everything else, because drawing takes long and can wait
constexpr int kStackSize = 16 * 1024;

// In direct mode, LVGL draws into the picture that is not shown, area by area. After the last one the
// two change places, and LVGL copies what is missing in the other one by itself.
void flush(lv_display_t *display, const lv_area_t *, std::uint8_t *picture) {
    if (lv_display_flush_is_last(display)) {
        static_cast<Lcd *>(lv_display_get_user_data(display))->show(reinterpret_cast<std::uint16_t *>(picture));
    }
    lv_display_flush_ready(display);
}

void connect_lvgl(Lcd &lcd) {
    lv_init();
    lv_tick_set_cb([] { return static_cast<std::uint32_t>(esp_timer_get_time() / 1000); });
    lv_display_t *display = lv_display_create(Lcd::kSize, Lcd::kSize);
    lv_display_set_user_data(display, &lcd);
    lv_display_set_flush_cb(display, flush);
    lv_display_set_buffers(display, lcd.frames()[0], lcd.frames()[1], Lcd::kSize * Lcd::kSize * 2,
                           LV_DISPLAY_RENDER_MODE_DIRECT);
}

}  // namespace

Display::Display(Lcd &lcd, GetFace get_face) : lcd_(lcd), get_face_(std::move(get_face)) {
    TaskHandle_t task;
    const TaskFunction_t entry = [](void *self) { static_cast<Display *>(self)->run(); };
    const bool started = xTaskCreate(entry, "display", kStackSize, this, kPriority, &task) == pdPASS;
    ESP_ERROR_CHECK(started ? ESP_OK : ESP_ERR_NO_MEM);
    task_ = task;
}

void Display::show(const View &view) {
    {
        const std::lock_guard lock(mutex_);
        next_ = view;
    }
    xTaskNotifyGive(static_cast<TaskHandle_t>(task_));
}

std::optional<View> Display::take_view() {
    const std::lock_guard lock(mutex_);
    return std::exchange(next_, std::nullopt);
}

void Display::run() {
    connect_lvgl(lcd_);
    Screen screen(lv_screen_active(), get_face_);
    while (true) {
        if (const auto view = take_view()) {
            lcd_.set_brightness(view->settings.brightness);
            screen.update(*view);
        }
        const std::uint32_t wait_ms = std::clamp<std::uint32_t>(lv_timer_handler(), 10, 1000);
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(wait_ms));
    }
}

}  // namespace netbell
