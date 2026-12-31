#pragma once

#include <stdexcept>

using esp_err_t = int;
constexpr esp_err_t ESP_OK = 0;

// A failing ESP_ERROR_CHECK restarts the real clock. Let a test inspect the state at that point.
inline void ESP_ERROR_CHECK(esp_err_t error) {
    if (error != ESP_OK) throw std::runtime_error("ESP_ERROR_CHECK");
}
inline void ESP_ERROR_CHECK_WITHOUT_ABORT(esp_err_t) {}
