#include "core/text.h"

#include <algorithm>
#include <charconv>

namespace netbell {

std::optional<int> count_characters(std::string_view text) {
    int count = 0;
    for (std::size_t i = 0; i < text.size(); ++count) {
        const auto byte = [&](std::size_t at) {
            return at < text.size() ? static_cast<unsigned char>(text[at]) : 0u;
        };
        const unsigned first = byte(i);
        int length;
        std::uint32_t value;
        if (first < 0x80) {
            length = 1, value = first;
        } else if (first >> 5 == 0b110) {
            length = 2, value = first & 0x1F;
        } else if (first >> 4 == 0b1110) {
            length = 3, value = first & 0x0F;
        } else if (first >> 3 == 0b11110) {
            length = 4, value = first & 0x07;
        } else {
            return std::nullopt;
        }
        for (int k = 1; k < length; ++k) {
            const unsigned next = byte(i + k);
            if (next >> 6 != 0b10) return std::nullopt;
            value = value << 6 | (next & 0x3F);
        }
        const std::uint32_t smallest[] = {0, 0, 0x80, 0x800, 0x10000};
        const bool surrogate = value >= 0xD800 && value <= 0xDFFF;
        if (value < smallest[length] || value > 0x10FFFF || surrogate) return std::nullopt;
        if (value < 0x20 || (value >= 0x7F && value < 0xA0)) return std::nullopt;  // control characters
        i += length;
    }
    return count;
}

std::optional<std::int64_t> parse_integer(std::string_view text) {
    std::int64_t value = 0;
    const char *end = text.data() + text.size();
    const auto result = std::from_chars(text.data(), end, value);
    if (result.ec != std::errc() || result.ptr != end) return std::nullopt;
    return value;
}

bool may_be_json_object(std::string_view json) {
    constexpr std::string_view whitespace = " \t\r\n";
    const auto start = json.find_first_not_of(whitespace);
    if (start == json.npos || json[start] != '{') return false;
    int depth = 0;
    bool in_text = false;
    for (std::size_t i = start; i < json.size(); ++i) {
        const char c = json[i];
        if (static_cast<unsigned char>(c) < 0x20 && (in_text || !whitespace.contains(c))) return false;
        if (in_text) {
            if (c == '\\') {
                // cJSON stores strings as C strings. An embedded zero would silently shorten a key or value.
                if (json.substr(++i, 1) == "u") {
                    const auto hex = json.substr(i + 1, 4);
                    if (hex.size() != 4 || hex == "0000" || hex.find_first_not_of("0123456789abcdefABCDEF") != hex.npos) {
                        return false;
                    }
                    i += 4;
                }
            } else if (c == '"') {
                in_text = false;
            }
        } else if (c == '"') {
            in_text = true;
        } else if (c == '{' || c == '[') {
            if (++depth > 4) return false;  // cJSON recurses for every bracket
        } else if (c == '}' || c == ']') {
            if (--depth == 0) return json.find_first_not_of(whitespace, i + 1) == json.npos;
        }
    }
    return false;
}

Record::Record(std::string_view text) {
    while (!text.empty()) {
        const std::string_view line = text.substr(0, text.find('\n'));
        text.remove_prefix(std::min(text.size(), line.size() + 1));
        const std::size_t equals = line.find('=');
        if (equals == std::string_view::npos) continue;
        fields_[std::string(line.substr(0, equals))] = line.substr(equals + 1);
    }
}

std::optional<std::string> Record::text(const std::string &name) const {
    const auto field = fields_.find(name);
    if (field == fields_.end()) return std::nullopt;
    return field->second;
}

std::optional<std::int64_t> Record::number(const std::string &name) const {
    const auto value = text(name);
    return value ? parse_integer(*value) : std::nullopt;
}

std::string Record::str() const {
    std::string text;
    for (const auto &[name, value] : fields_) text += name + '=' + value + '\n';
    return text;
}

}  // namespace netbell
