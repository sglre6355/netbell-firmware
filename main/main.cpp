#include <memory>

#include "bell_motor.h"
#include "core_task.h"
#include "device.h"
#include "display.h"
#include "i2s_speaker.h"
#include "inputs.h"
#include "io_expander.h"
#include "lcd.h"
#include "nvs_storage.h"
#include "system_clock.h"

using namespace netbell;

// The one place that creates everything and connects it. All of it lives as long as the firmware.
extern "C" void app_main() {
    // This order is part of the hardware's needs, see "Startup order" in docs/hardware.md.
    static IoExpander expander;
    static Lcd lcd(expander);
    static BellMotor motor(expander);

    static Display display(lcd);
    static Inputs inputs(expander);
    static I2sSpeaker speaker;

    start_storage();
    static NvsStorage storage(NvsStorage::Area::User);
    static FactoryReset factory_reset;
    static SystemClock clock;
    const Core::Ports ports{clock, motor, speaker, storage, factory_reset};
    static CoreTask core(std::make_unique<Core>(ports, describe_device()), inputs);
    core.add_listener([](const View &view) { display.show(view); });
}
