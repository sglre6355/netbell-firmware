#pragma once

#include <esp_crt_bundle.h>
#include <esp_https_ota.h>

#include <optional>
#include <string>
#include <utility>

namespace netbell {

// The image at the update address.
class RemoteImage {
public:
    explicit RemoteImage(const std::string &url) {
        esp_http_client_config_t http = {};
        http.url = url.c_str();
        http.crt_bundle_attach = esp_crt_bundle_attach;
        http.timeout_ms = 20'000;
        http.keep_alive_enable = true;
        http.buffer_size = 4096;
        http.buffer_size_tx = 4096;  // download services redirect to very long addresses
        esp_https_ota_config_t config = {};
        config.http_config = &http;
        if (esp_https_ota_begin(&config, &handle_) != ESP_OK) handle_ = nullptr;
    }
    ~RemoteImage() {
        if (handle_) esp_https_ota_abort(handle_);
    }
    RemoteImage(const RemoteImage &) = delete;
    RemoteImage &operator=(const RemoteImage &) = delete;

    // Reads only the beginning. Empty if there is no image.
    std::optional<std::string> version() {
        esp_app_desc_t description;
        if (!handle_ || esp_https_ota_get_img_desc(handle_, &description) != ESP_OK) return std::nullopt;
        return description.version;
    }

    // Writes the next part to the flash. False if there is no more, or after an error.
    bool load() {
        const int loaded = esp_https_ota_get_image_len_read(handle_);
        error_ = esp_https_ota_perform(handle_);
        const bool moves = esp_https_ota_get_image_len_read(handle_) > loaded;
        silent_loads_ = moves ? 0 : silent_loads_ + 1;
        return error_ == ESP_ERR_HTTPS_OTA_IN_PROGRESS && silent_loads_ < kMaxSilentLoads;
    }

    int percent() const {
        const int size = esp_https_ota_get_image_size(handle_);  // negative if the server does not tell
        return size > 0 ? static_cast<int>(100LL * esp_https_ota_get_image_len_read(handle_) / size) : 0;
    }

    // Checks the image. If all is well, it runs after the next restart.
    bool install() {
        return error_ == ESP_OK && esp_https_ota_is_complete_data_received(handle_) &&
               esp_https_ota_finish(std::exchange(handle_, nullptr)) == ESP_OK;
    }

private:
    static constexpr int kMaxSilentLoads = 5;  // each of them has waited for timeout_ms

    esp_https_ota_handle_t handle_ = nullptr;
    esp_err_t error_ = ESP_OK;
    int silent_loads_ = 0;
};

}  // namespace netbell
