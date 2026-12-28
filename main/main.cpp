#include <esp_check.h>
#include <esp_event.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_netif.h>

#include <memory>

#include "bell_motor.h"
#include "ble_setup.h"
#include "core_task.h"
#include "device.h"
#include "display.h"
#include "files/device_files.h"
#include "i2s_speaker.h"
#include "inputs.h"
#include "io_expander.h"
#include "lan_page.h"
#include "lcd.h"
#include "matter_node.h"
#include "mqtt_remote.h"
#include "nvs_storage.h"
#include "system_clock.h"
#include "updater.h"
#include "wifi.h"

using namespace netbell;

// The one place that creates everything and connects it. All of it lives as long as the firmware.
extern "C" void app_main() {
    // This order is part of the hardware's needs, see "Startup order" in docs/hardware.md.
    static IoExpander expander;
    static Lcd lcd(expander);
    static BellMotor motor(expander);

    start_storage(DeviceFiles::erase);
    static NvsStorage storage(NvsStorage::Area::User);
    static NvsStorage permanent_storage(NvsStorage::Area::Permanent);
    static DeviceFiles files(permanent_storage, restarted_after_crash());

    static Display display(lcd, [] { return files.store().face(); });
    static Inputs inputs(expander);
    static I2sSpeaker speaker([] { return files.store().sound(); });

    static FactoryReset factory_reset;
    static SystemClock clock;
    const Core::Ports ports{clock, motor, speaker, storage, files, factory_reset};
    static CoreTask core(std::make_unique<Core>(ports, describe_device()), inputs);
    core.add_listener([](const View &view) { display.show(view); });
    files.report_to(core);

    // From here on, the clock works. The rest needs a network or offers one.
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    start_sntp();
    static Wifi wifi([](const WifiStatus &status) {
        core.post([status](Core &core) { core.report(status); });
    });
    static Updater updater(core, permanent_storage);
    static BleSetup ble_setup(core, wifi, updater, files.store());
    static LanPage lan_page(core, files.store());
    static MatterNode matter(core, storage, ble_setup.services());  // starts Wi-Fi and Bluetooth
    static MqttRemote mqtt(core);
    core.add_listener([](const View &view) {
        updater.update(view);
        ble_setup.update(view);
        lan_page.update(view);
        matter.update(view);
        mqtt.update(view);
    });
    if (!wifi.has_network() || updater.needs_setup_service()) {
        core.post([](Core &core) { core.start_setup_mode(); });
    }

    ESP_LOGI("main", "started, free internal RAM: %u bytes, largest block: %u bytes",
             heap_caps_get_free_size(MALLOC_CAP_INTERNAL), heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
}
