#include "core/time_zone.h"

#include <algorithm>
#include <cctype>

namespace netbell {
namespace {

constexpr int kHour = 3600;
constexpr Seconds kDay = 24 * kHour;

bool is_leap(int year) { return (year % 4 == 0 && year % 100 != 0) || year % 400 == 0; }

// Reads the text from left to right. Every function returns false if the text does not fit.
class Reader {
public:
    explicit Reader(std::string_view text) : rest_(text) {}

    bool at_end() const { return rest_.empty(); }
    bool next_is(char c) const { return !rest_.empty() && rest_.front() == c; }

    bool skip(char c) {
        if (!next_is(c)) return false;
        rest_.remove_prefix(1);
        return true;
    }

    bool number(int min, int max, int &value) {
        std::size_t digits = 0;
        value = 0;
        while (digits < rest_.size() && digits < 3 && is_digit(rest_[digits])) {
            value = value * 10 + (rest_[digits] - '0');
            ++digits;
        }
        rest_.remove_prefix(digits);
        return digits > 0 && value >= min && value <= max;
    }

    // Three or more letters, or anything made of letters, digits, + and - between < and >.
    bool name() {
        const bool quoted = skip('<');
        std::size_t length = 0;
        while (length < rest_.size() && fits_name(rest_[length], quoted)) ++length;
        rest_.remove_prefix(length);
        return length >= 3 && (!quoted || skip('>'));
    }

    // [+-]hh[:mm[:ss]], in seconds
    bool time(int max_hours, int &seconds) {
        const bool negative = skip('-');
        if (!negative) skip('+');
        int hours, minutes = 0, secs = 0;
        if (!number(0, max_hours, hours)) return false;
        if (skip(':')) {
            if (!number(0, 59, minutes)) return false;
            if (skip(':') && !number(0, 59, secs)) return false;
        }
        seconds = (hours * 60 + minutes) * 60 + secs;
        if (negative) seconds = -seconds;
        return true;
    }

private:
    static bool is_digit(char c) { return c >= '0' && c <= '9'; }
    static bool fits_name(char c, bool quoted) {
        return std::isalpha(static_cast<unsigned char>(c)) ||
               (quoted && (is_digit(c) || c == '+' || c == '-'));
    }

    std::string_view rest_;
};

}  // namespace

std::optional<TimeZone> TimeZone::parse(std::string_view text) {
    const auto read_change = [](Reader &reader, Change &change) {
        change = {Change::Kind::DayOfYear, 0, 0, 0, 2 * kHour};
        if (reader.skip('M')) {
            change.kind = Change::Kind::Month;
            if (!reader.number(1, 12, change.month) || !reader.skip('.')) return false;
            if (!reader.number(1, 5, change.week) || !reader.skip('.')) return false;
            if (!reader.number(0, 6, change.day)) return false;
        } else if (reader.skip('J')) {
            change.kind = Change::Kind::Julian;
            if (!reader.number(1, 365, change.day)) return false;
        } else if (!reader.number(0, 365, change.day)) {
            return false;
        }
        return !reader.skip('/') || reader.time(167, change.time);
    };

    Reader reader(text);
    TimeZone zone;
    int west;
    if (!reader.name() || !reader.time(24, west)) return std::nullopt;
    zone.standard_offset_ = -west;
    if (reader.at_end()) return zone;

    Summer summer{zone.standard_offset_ + kHour, {}, {}};
    if (!reader.name()) return std::nullopt;
    if (!reader.at_end() && !reader.next_is(',')) {
        if (!reader.time(24, west)) return std::nullopt;
        summer.offset = -west;
    }
    // Without rules, those of the USA apply, as in other implementations.
    Reader usual(",M3.2.0,M11.1.0");
    Reader &rules = reader.at_end() ? usual : reader;
    if (!rules.skip(',') || !read_change(rules, summer.start)) return std::nullopt;
    if (!rules.skip(',') || !read_change(rules, summer.end)) return std::nullopt;
    if (!rules.at_end()) return std::nullopt;
    zone.summer_ = summer;
    return zone;
}

// In local time, as seconds since 1970
Seconds TimeZone::Change::in_year(int year) const {
    std::int64_t days = 0;
    switch (kind) {
        case Kind::Month: {
            const Date first{year, month, 1};
            days = days_since_1970(first) + (day - weekday(first) + 7) % 7 + (week - 1) * 7;
            if (week == 5 && date_from_days(days).month != month) days -= 7;  // 5 means the last one
            break;
        }
        case Kind::Julian:  // counts from 1 and leaves out 29 February
            days = days_since_1970({year, 1, 1}) + day - 1 + (is_leap(year) && day >= 60 ? 1 : 0);
            break;
        case Kind::DayOfYear:
            days = days_since_1970({year, 1, 1}) + day;
            break;
    }
    return days * kDay + time;
}

int TimeZone::offset(Seconds utc) const {
    if (!summer_) return standard_offset_;

    const Seconds standard = utc + standard_offset_;
    const int year = date_from_days((standard - (standard % kDay + kDay) % kDay) / kDay).year;
    const Seconds start = summer_->start.in_year(year) - standard_offset_;
    const Seconds end = summer_->end.in_year(year) - summer_->offset;
    const bool summer = start < end ? utc >= start && utc < end : utc >= start || utc < end;
    return summer ? summer_->offset : standard_offset_;
}

std::tm TimeZone::local(Seconds utc) const {
    const Seconds local = utc + offset(utc);
    const Seconds second_of_day = (local % kDay + kDay) % kDay;
    const Date date = date_from_days((local - second_of_day) / kDay);

    std::tm tm{};
    tm.tm_year = date.year - 1900;
    tm.tm_mon = date.month - 1;
    tm.tm_mday = date.day;
    tm.tm_hour = static_cast<int>(second_of_day / kHour);
    tm.tm_min = static_cast<int>(second_of_day % kHour / 60);
    tm.tm_sec = static_cast<int>(second_of_day % 60);
    tm.tm_wday = weekday(date);
    tm.tm_yday = static_cast<int>(days_since_1970(date) - days_since_1970({date.year, 1, 1}));
    tm.tm_isdst = summer_ && offset(utc) == summer_->offset;
    return tm;
}

Seconds TimeZone::utc(Date date, int hour, int minute) const {
    const Seconds local = days_since_1970(date) * kDay + hour * kHour + minute * 60;
    if (!summer_) return local - standard_offset_;

    const auto [smaller, larger] = std::minmax(standard_offset_, summer_->offset);
    if (offset(local - larger) == larger) return local - larger;  // the earlier of the two moments
    return local - smaller;  // also right for a skipped time: the smaller one applies before it
}

}  // namespace netbell
