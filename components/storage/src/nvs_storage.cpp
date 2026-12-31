#include "nvs_storage.h"

#include <esp_check.h>
#include <esp_log.h>
#include <esp_system.h>
#include <nvs.h>
#include <nvs_flash.h>

#include <map>

namespace netbell {
namespace {

const char *const TAG = "storage";

const std::string kResetKey = "factory_reset";

const char *name_of(NvsStorage::Area area) {
    return area == NvsStorage::Area::Permanent ? "permanent" : "netbell";
}

std::map<std::string, std::string> load_all(NvsStorage::Area area) {
    NvsStorage storage(area);
    std::map<std::string, std::string> values;
    nvs_iterator_t entry = nullptr;
    esp_err_t error = nvs_entry_find(NVS_DEFAULT_PART_NAME, name_of(area), NVS_TYPE_STR, &entry);
    for (; error == ESP_OK; error = nvs_entry_next(&entry)) {
        nvs_entry_info_t info;
        nvs_entry_info(entry, &info);
        if (auto value = storage.load(info.key)) values[info.key] = *value;
    }
    nvs_release_iterator(entry);
    return values;
}

void erase_all() {
    ESP_ERROR_CHECK(nvs_flash_erase());
    ESP_ERROR_CHECK(nvs_flash_init());
}

}  // namespace

NvsStorage::NvsStorage(Area area) { ESP_ERROR_CHECK(nvs_open(name_of(area), NVS_READWRITE, &handle_)); }

std::optional<std::string> NvsStorage::load(const std::string &key) {
    std::size_t size;  // with the zero at the end
    if (nvs_get_str(handle_, key.c_str(), nullptr, &size) != ESP_OK) return std::nullopt;
    std::string value(size, '\0');
    if (nvs_get_str(handle_, key.c_str(), value.data(), &size) != ESP_OK) return std::nullopt;
    value.resize(size - 1);
    return value;
}

bool NvsStorage::save(const std::string &key, const std::string &value) {
    esp_err_t error = nvs_set_str(handle_, key.c_str(), value.c_str());
    if (error == ESP_OK) error = nvs_commit(handle_);
    if (error != ESP_OK) ESP_LOGE(TAG, "cannot store %s: %s", key.c_str(), esp_err_to_name(error));
    return error == ESP_OK;
}

bool NvsStorage::erase(const std::string &key) {
    esp_err_t error = nvs_erase_key(handle_, key.c_str());
    if (error == ESP_ERR_NVS_NOT_FOUND) return true;
    if (error == ESP_OK) error = nvs_commit(handle_);
    if (error != ESP_OK) ESP_LOGE(TAG, "cannot erase %s: %s", key.c_str(), esp_err_to_name(error));
    return error == ESP_OK;
}

void start_storage(const std::function<void()> &erase_rest) {
    if (nvs_flash_init() != ESP_OK) {
        ESP_LOGE(TAG, "NVS is damaged, starting with an empty one");
        erase_all();
    }
    if (!NvsStorage(NvsStorage::Area::User).load(kResetKey)) return;

    ESP_LOGW(TAG, "factory reset");
    erase_rest();
    const auto permanent = load_all(NvsStorage::Area::Permanent);
    erase_all();
    NvsStorage storage(NvsStorage::Area::Permanent);
    for (const auto &[key, value] : permanent) storage.save(key, value);
}

void FactoryReset::factory_reset() {
    NvsStorage(NvsStorage::Area::User).save(kResetKey, "1");
    esp_restart();
}

}  // namespace netbell
