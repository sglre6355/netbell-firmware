#pragma once

#include <compare>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace netbell {

struct Date {
    int year;
    int month;  // 1 to 12
    int day;

    auto operator<=>(const Date &) const = default;
};

std::int64_t days_since_1970(Date date);
Date date_from_days(std::int64_t days_since_1970);
int weekday(Date date);  // 0 is Sunday, as in std::tm

// Text in the form 2026-12-31. Dates that do not exist are refused.
std::string to_string(Date date);
std::optional<Date> parse_date(std::string_view text);

}  // namespace netbell
