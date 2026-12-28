#include "files/device_files.h"

#include <esp_check.h>
#include <esp_partition.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include "core_task.h"

extern const char kDefaultFace[] asm("_binary_analog_json_start");

namespace netbell {
namespace {

constexpr int kStackSize = 6 * 1024;
constexpr int kPriority = 3;
constexpr std::uint64_t kLongRun = 10 * 60 * 1'000'000;  // of esp_timer

class PartitionFlash : public Flash {
public:
    bool read(std::size_t offset, std::span<std::uint8_t> buffer) const override {
        return esp_partition_read(partition_, offset, buffer.data(), buffer.size()) == ESP_OK;
    }
    bool erase(std::size_t offset, std::size_t size) override {
        return esp_partition_erase_range(partition_, offset, size) == ESP_OK;
    }
    bool write(std::size_t offset, std::span<const std::uint8_t> bytes) override {
        return esp_partition_write(partition_, offset, bytes.data(), bytes.size()) == ESP_OK;
    }

private:
    static const esp_partition_t *find() {
        const esp_partition_t *partition =
            esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "spare");
        ESP_ERROR_CHECK(partition ? ESP_OK : ESP_ERR_NOT_FOUND);
        return partition;
    }
    const esp_partition_t *const partition_ = find();
};

}  // namespace

DeviceFiles::DeviceFiles(Storage &storage, bool after_crash)
    : flash_(std::make_unique<PartitionFlash>()), store_(std::make_unique<FileStore>(*flash_, storage, kDefaultFace)) {
    store_->start(after_crash);
}

DeviceFiles::~DeviceFiles() = default;

void DeviceFiles::report_to(CoreTask &core) {
    store_->set_listener(
        [&core](const FileStatus &status) { core.post([status](Core &core) { core.report(status); }); });

    struct Context {
        CoreTask &core;
        FileStore &store;
    };
    esp_timer_create_args_t args = {};
    args.name = "long_run";
    args.arg = new Context{core, *store_};  // lives as long as the firmware
    args.callback = [](void *arg) {
        const Context &context = *static_cast<Context *>(arg);
        context.core.post([&store = context.store](Core &) { store.has_run_long(); });
    };
    esp_timer_handle_t timer;
    ESP_ERROR_CHECK(esp_timer_create(&args, &timer));
    ESP_ERROR_CHECK(esp_timer_start_once(timer, kLongRun));
}

// The core asks for it, and its task must not wait for the flash.
bool DeviceFiles::reset_face() {
    if (!store_->claim_reset()) return false;
    const TaskFunction_t reset = [](void *store) {
        static_cast<FileStore *>(store)->reset_face();
        vTaskDelete(nullptr);
    };
    const bool started = xTaskCreate(reset, "reset_face", kStackSize, store_.get(), kPriority, nullptr) == pdPASS;
    ESP_ERROR_CHECK(started ? ESP_OK : ESP_ERR_NO_MEM);
    return true;
}

void DeviceFiles::erase() {
    PartitionFlash flash;
    FileStore::erase(flash);
}

}  // namespace netbell
