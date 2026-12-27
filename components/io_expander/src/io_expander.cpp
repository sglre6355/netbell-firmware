#include "io_expander.h"

#include <driver/i2c_master.h>
#include <esp_check.h>
#include <esp_log.h>

#include <cstdint>

namespace netbell {
namespace {

const char *const TAG = "io_expander";

constexpr gpio_num_t kSda = GPIO_NUM_15;
constexpr gpio_num_t kScl = GPIO_NUM_7;
constexpr std::uint8_t kAddress = 0x20;
constexpr int kTimeoutMs = 20;

constexpr std::uint8_t kInputRegister = 0;
constexpr std::uint8_t kOutputRegister = 1;
constexpr std::uint8_t kDirectionRegister = 3;  // 1 is an input

constexpr std::uint8_t bit(IoExpander::Pin pin) { return 1 << static_cast<int>(pin); }

constexpr std::uint8_t kOutputPins =
    bit(IoExpander::Pin::BacklightEnable) | bit(IoExpander::Pin::LcdReset) | bit(IoExpander::Pin::MotorEnable);

}  // namespace

IoExpander::IoExpander() : outputs_(bit(Pin::LcdReset)) {
    i2c_master_bus_config_t bus = {};
    bus.i2c_port = I2C_NUM_0;
    bus.sda_io_num = kSda;
    bus.scl_io_num = kScl;
    bus.clk_source = I2C_CLK_SRC_DEFAULT;
    bus.glitch_ignore_cnt = 7;
    bus.flags.enable_internal_pullup = true;
    ESP_ERROR_CHECK(i2c_new_master_bus(&bus, &bus_));

    i2c_device_config_t device = {};
    device.device_address = kAddress;
    device.scl_speed_hz = 400'000;
    ESP_ERROR_CHECK(i2c_master_bus_add_device(bus_, &device, &device_));

    // The levels come first, because outputs default to high. Without the expander there is no display and
    // no button, so another start is the only thing left to try.
    const bool ready = write_register(kOutputRegister, outputs_) &&
                       write_register(kDirectionRegister, static_cast<std::uint8_t>(~kOutputPins));
    ESP_ERROR_CHECK(ready ? ESP_OK : ESP_ERR_NOT_FOUND);
}

void IoExpander::set(Pin pin, bool high) {
    outputs_ = high ? outputs_ | bit(pin) : outputs_ & ~bit(pin);
    write_register(kOutputRegister, outputs_);
}

std::optional<bool> IoExpander::read(Pin pin) {
    std::uint8_t inputs;
    if (i2c_master_transmit_receive(device_, &kInputRegister, 1, &inputs, 1, kTimeoutMs) != ESP_OK) {
        i2c_master_bus_reset(bus_);
        return std::nullopt;
    }
    return inputs & bit(pin);
}

bool IoExpander::write_register(std::uint8_t address, std::uint8_t value) {
    const std::uint8_t data[] = {address, value};
    for (int attempt = 0; attempt < 5; ++attempt) {
        if (i2c_master_transmit(device_, data, sizeof data, kTimeoutMs) == ESP_OK) return true;
        i2c_master_bus_reset(bus_);  // a restart in the middle of a transfer can leave the bus blocked
    }
    ESP_LOGE(TAG, "no answer");
    return false;
}

}  // namespace netbell
