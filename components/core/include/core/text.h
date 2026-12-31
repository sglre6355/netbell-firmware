#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace netbell {

// The number of characters in valid UTF-8 without control characters, or empty for any other text.
std::optional<int> count_characters(std::string_view text);

std::optional<std::int64_t> parse_integer(std::string_view text);

// Check the framing, nesting and string limits before passing one object to cJSON.
// The parser still has to check the syntax.
bool may_be_json_object(std::string_view json);

// The form in which the core stores records: one "name=value" on each line. The values must not
// contain line breaks. Unknown names do no harm, so that an older firmware can read the records of
// a newer one after a rollback.
class Record {
public:
    Record() = default;
    explicit Record(std::string_view text);

    void set(const std::string &name, std::string_view value) { fields_[name] = value; }
    void set(const std::string &name, std::int64_t value) { fields_[name] = std::to_string(value); }

    std::optional<std::string> text(const std::string &name) const;
    std::optional<std::int64_t> number(const std::string &name) const;

    std::string str() const;

private:
    std::map<std::string, std::string> fields_;
};

}  // namespace netbell
