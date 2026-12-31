#pragma once

#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

// Messages of any length over BLE, where one write or notification holds little, docs/ble.md. A message
// goes in pieces, and every piece starts with a byte that tells whether it is the first or the last one.
namespace netbell {

// Puts messages together again.
class MessageReader {
public:
    // Returns the message once its last piece is there. A broken or oversized message yields empty text.
    std::optional<std::string> add(std::string_view piece);

private:
    std::string message_;
    bool receiving_ = false;
};

// piece_size includes the first byte. Stop on the first failure. Pause between short bursts
// so the BLE stack can process controller events even when send() never runs out of data buffers.
bool send_message(std::string_view message, std::size_t piece_size,
                  const std::function<bool(const std::string &)> &send,
                  const std::function<void()> &pause = {});

}  // namespace netbell
