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
    const char flags = piece.front();
    piece.remove_prefix(1);
    if (flags & kFirst) {
        message_.clear();
        receiving_ = true;
    }
    if ((flags & ~(kFirst | kLast)) || piece.size() > kMaxSize - message_.size()) {
        message_.clear();
        receiving_ = false;  // ignore the rest, even if the prefix was valid JSON
    }
    if (receiving_) message_ += piece;
    if (!(flags & kLast)) return std::nullopt;
    receiving_ = false;
    return std::exchange(message_, {});
}

std::vector<std::string> split_message(std::string_view message, std::size_t piece_size) {
    if (piece_size < 2) return {};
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
