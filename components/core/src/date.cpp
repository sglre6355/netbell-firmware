#include "core/date.h"

#include <charconv>
#include <cstdio>

namespace netbell {

// Both conversions count in years that start on 1 March, so that the leap day comes last.
// See https://howardhinnant.github.io/date_algorithms.html
std::int64_t days_since_1970(Date date) {
    const std::int64_t year = date.month <= 2 ? date.year - 1 : date.year;
    const std::int64_t era = (year >= 0 ? year : year - 399) / 400;
    const std::int64_t year_of_era = year - era * 400;
    const std::int64_t month = date.month > 2 ? date.month - 3 : date.month + 9;
    const std::int64_t day_of_year = (153 * month + 2) / 5 + date.day - 1;
    return era * 146097 + year_of_era * 365 + year_of_era / 4 - year_of_era / 100 + day_of_year - 719468;
}

Date date_from_days(std::int64_t days) {
    days += 719468;
    const std::int64_t era = (days >= 0 ? days : days - 146096) / 146097;
    const std::int64_t day_of_era = days - era * 146097;
    const std::int64_t year_of_era =
        (day_of_era - day_of_era / 1460 + day_of_era / 36524 - day_of_era / 146096) / 365;
    const std::int64_t day_of_year = day_of_era - (365 * year_of_era + year_of_era / 4 - year_of_era / 100);
    const std::int64_t month = (5 * day_of_year + 2) / 153;

    Date date;
    date.day = static_cast<int>(day_of_year - (153 * month + 2) / 5 + 1);
    date.month = static_cast<int>(month < 10 ? month + 3 : month - 9);
    date.year = static_cast<int>(year_of_era + era * 400 + (date.month <= 2 ? 1 : 0));
    return date;
}

int weekday(Date date) {
    const std::int64_t days = days_since_1970(date) + 4;  // 1 January 1970 was a Thursday
    return static_cast<int>((days % 7 + 7) % 7);
}

std::string to_string(Date date) {
    char text[32];
    std::snprintf(text, sizeof text, "%04d-%02d-%02d", date.year, date.month, date.day);
    return text;
}

std::optional<Date> parse_date(std::string_view text) {
    if (text.size() != 10 || text[4] != '-' || text[7] != '-') return std::nullopt;

    const auto number = [&](std::size_t start, std::size_t length) {
        int value = -1;
        const char *end = text.data() + start + length;
        const auto result = std::from_chars(text.data() + start, end, value);
        return result.ptr == end ? value : -1;
    };
    const Date date{number(0, 4), number(5, 2), number(8, 2)};
    if (date.year < 1970 || date.month < 1 || date.month > 12 || date.day < 1) return std::nullopt;
    if (date_from_days(days_since_1970(date)) != date) return std::nullopt;  // such as 30 February
    return date;
}

}  // namespace netbell
