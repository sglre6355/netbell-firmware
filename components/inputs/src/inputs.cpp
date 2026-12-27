#include "inputs.h"

#include <driver/gpio.h>
#include <esp_check.h>

namespace netbell {
namespace {

constexpr gpio_num_t kSlideSwitch = GPIO_NUM_44;  // low while on

}  // namespace

Inputs::Inputs(IoExpander &expander) : expander_(expander) {
    gpio_config_t config = {};
    config.pin_bit_mask = 1ULL << kSlideSwitch;
    config.mode = GPIO_MODE_INPUT;
    config.pull_up_en = GPIO_PULLUP_ENABLE;
    ESP_ERROR_CHECK(gpio_config(&config));
}

bool Inputs::button_down() { return !expander_.read(IoExpander::Pin::Button).value_or(true); }

bool Inputs::switch_on() const { return gpio_get_level(kSlideSwitch) == 0; }

}  // namespace netbell
