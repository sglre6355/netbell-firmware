#include "core/alarm.h"

namespace netbell {

const char *to_string(Schedule schedule) {
    switch (schedule) {
        case Schedule::Once: return "once";
        case Schedule::Date: return "date";
        case Schedule::Weekdays: return "weekdays";
    }
    return "";
}

std::optional<Schedule> parse_schedule(std::string_view text) {
    for (const Schedule schedule : {Schedule::Once, Schedule::Date, Schedule::Weekdays}) {
        if (text == to_string(schedule)) return schedule;
    }
    return std::nullopt;
}

}  // namespace netbell
