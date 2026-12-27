#include "bell_motor.h"
#include "display.h"
#include "io_expander.h"
#include "lcd.h"

using namespace netbell;

// The one place that creates everything and connects it. All of it lives as long as the firmware.
extern "C" void app_main() {
    // This order is part of the hardware's needs, see "Startup order" in docs/hardware.md.
    static IoExpander expander;
    static Lcd lcd(expander);
    static BellMotor motor(expander);

    static Display display(lcd);
    display.show({});
}
