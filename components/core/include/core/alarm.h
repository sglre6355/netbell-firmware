#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include "core/date.h"

namespace netbell {

inline constexpr int kMaxAlarms = 50;
inline constexpr int kMaxNameLength = 32;  // characters, not bytes

enum class Schedule { Once, Date, Weekdays };

// What an alarm can do is described in docs/alarms.md.
struct Alarm {
    int id = 0;  // 1 to 50, 0 for a new alarm
    bool enabled = true;
    std::string name;
    int hour = -1;  // must be set
    int minute = -1;
    Schedule schedule = Schedule::Once;
    std::optional<Date> date;  // set by the user for Schedule::Date, worked out for Schedule::Once
    int weekdays = 0;  // bit 0 is Sunday, bit 6 is Saturday
    std::optional<Date> paused_until;  // only for Schedule::Weekdays
    int ring_seconds = 30;
    int pause_seconds = 30;
    int rings = 5;
    bool snooze = true;
    int snooze_minutes = 5;
    int snoozes = 3;

    bool operator==(const Alarm &) const = default;
};

// The numbers of an alarm, for everything that treats them alike: checks, storage and clients.
struct AlarmNumber {
    const char *name;
    int Alarm::*value;
    int min, max;
};
inline constexpr AlarmNumber kAlarmNumbers[] = {
    {"hour", &Alarm::hour, 0, 23},
    {"minute", &Alarm::minute, 0, 59},
    {"ring_seconds", &Alarm::ring_seconds, 1, 30},
    {"pause_seconds", &Alarm::pause_seconds, 5, 60},
    {"rings", &Alarm::rings, 1, 20},
    {"snooze_minutes", &Alarm::snooze_minutes, 1, 30},
    {"snoozes", &Alarm::snoozes, 1, 10},
};

const char *to_string(Schedule schedule);
std::optional<Schedule> parse_schedule(std::string_view text);

}  // namespace netbell
