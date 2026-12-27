#pragma once

#include <cstdint>
#include <optional>

struct i2c_master_dev_t;
struct i2c_master_bus_t;

namespace netbell {

// The TCA9554 on the board, docs/hardware.md. After the start of the firmware only the core's task uses
// it, so it has no lock.
class IoExpander {
public:
    enum class Pin : std::uint8_t {  // the bit in the registers
        BacklightEnable = 1,
        LcdReset = 2,  // active low
        MotorEnable = 3,
        Button = 4,  // low while pressed
    };

    // Puts the motor driver into standby, so this has to come before anything else.
    IoExpander();

    void set(Pin pin, bool high);
    std::optional<bool> read(Pin pin);  // empty if the expander does not answer

private:
    bool write_register(std::uint8_t address, std::uint8_t value);

    i2c_master_bus_t *bus_;
    i2c_master_dev_t *device_;
    std::uint8_t outputs_;
};

}  // namespace netbell
