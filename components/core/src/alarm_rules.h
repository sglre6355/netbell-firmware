#pragma once

#include <optional>

#include "core/alarm.h"
#include "core/time_zone.h"
#include "core/text.h"

namespace netbell {

inline constexpr Seconds kEndOfCalendar = 253402300800;  // 10000-01-01 UTC, beyond four-digit dates

// The name of the first field that does not fit, or nullptr
const char *find_mistake(const Alarm &alarm);

// The latest moment up to now when the alarm was due, or the first one after now. For weekday alarms,
// the past only reaches back to the day before. Neither looks at whether the alarm is switched on.
std::optional<Seconds> last_due(const Alarm &alarm, const TimeZone &zone, Seconds now);
std::optional<Seconds> next_due(const Alarm &alarm, const TimeZone &zone, Seconds now);

// The day on which the clock shows the time of the alarm next, for alarms set for once
Date next_day(const Alarm &alarm, const TimeZone &zone, Seconds now);

void write(const Alarm &alarm, Record &record);
std::optional<Alarm> read_alarm(const Record &record);  // empty if it is damaged

}  // namespace netbell
