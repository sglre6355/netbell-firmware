#include "message.h"

#include <utility>

namespace netbell {
namespace {

constexpr std::size_t kMaxSize = 8 * 1024;

constexpr char kFirst = 1 << 0;
constexpr char kLast = 1 << 1;

}  // namespace

std::optional<std::string> MessageReader::add(std::string_view piece) {
    if (piece.empty()) return std::nullopt;
    if (piece[0] & kFirst) message_.clear();
    message_ += piece.substr(1, kMaxSize - message_.size());
    if (!(piece[0] & kLast)) return std::nullopt;
    return std::exchange(message_, {});
}

std::vector<std::string> split_message(std::string_view message, std::size_t piece_size) {
    std::vector<std::string> pieces;
    char flags = kFirst;
    do {
        const std::string_view content = message.substr(0, piece_size - 1);
        message.remove_prefix(content.size());
        if (message.empty()) flags |= kLast;
        pieces.push_back(flags + std::string(content));
        flags = 0;
    } while (!message.empty());
    return pieces;
}

}  // namespace netbell
