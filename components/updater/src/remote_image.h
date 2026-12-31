#pragma once

#include <bootloader_common.h>
#include <esp_app_desc.h>
#include <esp_crt_bundle.h>
#include <esp_http_client.h>
#include <esp_ota_ops.h>

#include <cstring>
#include <memory>
#include <utility>

#include "download.h"

namespace netbell {

// Stream the response ourselves so a redirect loop or a stalled image header cannot keep
// esp_https_ota_begin or esp_https_ota_get_img_desc waiting forever.
class RemoteImage {
public:
    explicit RemoteImage(const std::string &url) {
        esp_http_client_config_t http = {};
        http.url = url.c_str();
        http.crt_bundle_attach = esp_crt_bundle_attach;
        http.timeout_ms = 20'000;
        http.buffer_size = kBufferSize;
        http.buffer_size_tx = 4096;  // download services redirect to very long addresses
        client_ = esp_http_client_init(&http);
    }
    ~RemoteImage() {
        if (writing_) esp_ota_abort(handle_);
        if (client_) esp_http_client_cleanup(client_);
    }
    RemoteImage(const RemoteImage &) = delete;
    RemoteImage &operator=(const RemoteImage &) = delete;

    // Probe without erasing flash. Keep the header for the first write if this version is new.
    std::optional<std::string> version() {
        if (!client_ || !open_download(*this)) return std::nullopt;
        slot_ = esp_ota_get_next_update_partition(nullptr);
        if (!slot_ || size_ > slot_->size) return std::nullopt;
        buffer_ = std::make_unique<char[]>(kBufferSize);
        if (!read_header({buffer_.get(), kHeaderSize}, [this](std::span<char> part) {
                return esp_http_client_read(client_, part.data(), part.size());
            })) return std::nullopt;

        esp_image_header_t header;
        std::memcpy(&header, buffer_.get(), sizeof header);
        if (header.magic != ESP_IMAGE_HEADER_MAGIC || header.chip_id != CONFIG_IDF_FIRMWARE_CHIP_ID ||
            !bootloader_common_check_chip_revision_validity(&header, true)) return std::nullopt;

        esp_app_desc_t description;
        std::memcpy(&description, buffer_.get() + kDescriptorAt, sizeof description);
        if (description.magic_word != ESP_APP_DESC_MAGIC_WORD) return std::nullopt;
        return image_version(description.version);
    }

    bool load() {
        int count = kHeaderSize;
        if (!writing_) {
            if (esp_ota_begin(slot_, OTA_WITH_SEQUENTIAL_WRITES, &handle_) != ESP_OK) return false;
            writing_ = true;
        } else {
            count = esp_http_client_read(client_, buffer_.get(), kBufferSize);
            // Return to the caller between timeouts so a change of address can cancel the download.
            if (count == -ESP_ERR_HTTP_EAGAIN) return ++silent_loads_ < kMaxSilentLoads;
            if (count <= 0) {
                complete_ = count == 0 && esp_http_client_is_complete_data_received(client_) &&
                            (!size_ || std::cmp_equal(written_, size_));
                return false;
            }
            silent_loads_ = 0;
        }
        if (static_cast<std::size_t>(count) > slot_->size - written_ ||
            esp_ota_write(handle_, buffer_.get(), count) != ESP_OK) return false;
        written_ += count;
        return true;
    }

    int percent() const { return size_ ? static_cast<int>(100LL * written_ / size_) : 0; }

    const esp_partition_t *finish() {
        if (!complete_) {
            // End even an interrupted write before another task can take the slot for BLE.
            if (std::exchange(writing_, false)) esp_ota_abort(handle_);
            return nullptr;
        }
        // A pending alarm can postpone the restart for hours. Release the TLS connection first.
        esp_http_client_cleanup(std::exchange(client_, nullptr));
        buffer_.reset();
        writing_ = false;  // esp_ota_end consumes the handle even if signature verification fails
        return esp_ota_end(handle_) == ESP_OK ? slot_ : nullptr;
    }

private:
    template <class Client>
    friend bool open_download(Client &client);

    bool https() const { return esp_http_client_get_transport_type(client_) == HTTP_TRANSPORT_OVER_SSL; }

    int open() {
        if (esp_http_client_open(client_, 0) != ESP_OK) return -1;
        size_ = esp_http_client_fetch_headers(client_);
        return size_ < 0 ? -1 : esp_http_client_get_status_code(client_);
    }

    bool redirect() {
        // Drop any cached body from the redirect, including same-host redirects.
        esp_http_client_close(client_);
        esp_http_client_clear_response_buffer(client_);
        return esp_http_client_set_redirection(client_) == ESP_OK;
    }

    static constexpr int kBufferSize = 4096;
    static constexpr int kMaxSilentLoads = 5;  // each read has already waited 20 seconds
    static constexpr int kDescriptorAt = sizeof(esp_image_header_t) + sizeof(esp_image_segment_header_t);
    static constexpr int kHeaderSize = kDescriptorAt + sizeof(esp_app_desc_t);

    esp_http_client_handle_t client_ = nullptr;
    std::unique_ptr<char[]> buffer_;
    const esp_partition_t *slot_ = nullptr;
    esp_ota_handle_t handle_ = 0;
    std::int64_t size_ = 0;  // zero for chunked responses
    std::size_t written_ = 0;
    int silent_loads_ = 0;
    bool writing_ = false;
    bool complete_ = false;
};

}  // namespace netbell
