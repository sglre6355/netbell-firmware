#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// Messages of any length over BLE, where one write or notification holds little, docs/ble.md. A message
// goes in pieces, and every piece starts with a byte that tells whether it is the first or the last one.
namespace netbell {

// Puts messages together again.
class MessageReader {
public:
    // Returns the message once its last piece is there. What exceeds 8 KB is missing in it.
    std::optional<std::string> add(std::string_view piece);

private:
    std::string message_;
};

// piece_size includes the first byte.
std::vector<std::string> split_message(std::string_view message, std::size_t piece_size);

}  // namespace netbell
