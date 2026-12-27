#pragma once

#include <ctime>
#include <optional>
#include <string_view>

#include "core/date.h"
#include "core/ports.h"

namespace netbell {

// A time zone in POSIX format, such as JST-9 or CET-1CEST,M3.5.0,M10.5.0/3.
class TimeZone {
public:
    static std::optional<TimeZone> parse(std::string_view text);

    std::tm local(Seconds utc) const;

    // The moment when clocks show this time. Around a change between standard and summer time, a time
    // that is skipped counts as if the clocks had not been changed yet, and one that comes twice
    // counts the first time.
    Seconds utc(Date date, int hour, int minute) const;

private:
    struct Change {
        enum class Kind { Month, Julian, DayOfYear } kind;
        int month, week, day;
        int time;  // seconds after midnight, may be negative or beyond a day

        Seconds in_year(int year) const;
    };
    struct Summer {
        int offset;
        Change start, end;
    };

    int offset(Seconds utc) const;

    int standard_offset_ = 0;  // seconds east of UTC, the opposite of POSIX
    std::optional<Summer> summer_;
};

}  // namespace netbell
