#include "alarm_rules.h"

#include <algorithm>

namespace netbell {
namespace {

Date day_of(const TimeZone &zone, Seconds utc) {
    const std::tm tm = zone.local(utc);
    return {tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday};
}

Date plus_days(Date date, int days) { return date_from_days(days_since_1970(date) + days); }

Seconds moment_on(const Alarm &alarm, const TimeZone &zone, Date date) {
    return zone.utc(date, alarm.hour, alarm.minute);
}

bool rings_on(const Alarm &alarm, Date date) {
    if (alarm.paused_until && date < *alarm.paused_until) return false;
    return alarm.weekdays >> weekday(date) & 1;
}

}  // namespace

const char *find_mistake(const Alarm &alarm) {
    const auto length = count_characters(alarm.name);
    if (!length || *length > kMaxNameLength) return "name";
    for (const AlarmNumber &number : kAlarmNumbers) {
        const int value = alarm.*number.value;
        if (value < number.min || value > number.max) return number.name;
    }
    if (alarm.schedule == Schedule::Date && !alarm.date) return "date";
    if (alarm.schedule == Schedule::Weekdays && (alarm.weekdays <= 0 || alarm.weekdays > 0x7F)) {
        return "weekdays";
    }
    return nullptr;
}

std::optional<Seconds> last_due(const Alarm &alarm, const TimeZone &zone, Seconds now) {
    if (alarm.schedule != Schedule::Weekdays) {
        if (!alarm.date) return std::nullopt;
        const Seconds moment = moment_on(alarm, zone, *alarm.date);
        return moment <= now ? std::optional(moment) : std::nullopt;
    }
    const Date today = day_of(zone, now);
    for (const Date date : {today, plus_days(today, -1)}) {
        const Seconds moment = moment_on(alarm, zone, date);
        if (rings_on(alarm, date) && moment <= now) return moment;
    }
    return std::nullopt;
}

std::optional<Seconds> next_due(const Alarm &alarm, const TimeZone &zone, Seconds now) {
    if (alarm.schedule != Schedule::Weekdays) {
        if (!alarm.date) return std::nullopt;
        const Seconds moment = moment_on(alarm, zone, *alarm.date);
        return moment > now ? std::optional(moment) : std::nullopt;
    }
    const Date today = day_of(zone, now);
    const Date first = std::max(today, alarm.paused_until.value_or(today));
    for (int days = 0; days <= 7; ++days) {
        const Date date = plus_days(first, days);
        const Seconds moment = moment_on(alarm, zone, date);
        if (rings_on(alarm, date) && moment > now) return moment;
    }
    return std::nullopt;
}

Date next_day(const Alarm &alarm, const TimeZone &zone, Seconds now) {
    const Date today = day_of(zone, now);
    return moment_on(alarm, zone, today) > now ? today : plus_days(today, 1);
}

void write(const Alarm &alarm, Record &record) {
    record.set("enabled", alarm.enabled);
    record.set("name", alarm.name);
    record.set("schedule", to_string(alarm.schedule));
    if (alarm.date) record.set("date", to_string(*alarm.date));
    record.set("weekdays", alarm.weekdays);
    if (alarm.paused_until) record.set("paused_until", to_string(*alarm.paused_until));
    record.set("snooze", alarm.snooze);
    for (const AlarmNumber &number : kAlarmNumbers) record.set(number.name, alarm.*number.value);
}

std::optional<Alarm> read_alarm(const Record &record) {
    Alarm alarm;
    alarm.enabled = record.number("enabled").value_or(alarm.enabled);
    alarm.name = record.text("name").value_or("");
    alarm.schedule = parse_schedule(record.text("schedule").value_or("")).value_or(alarm.schedule);
    alarm.date = parse_date(record.text("date").value_or(""));
    alarm.weekdays = static_cast<int>(record.number("weekdays").value_or(0));
    alarm.paused_until = parse_date(record.text("paused_until").value_or(""));
    alarm.snooze = record.number("snooze").value_or(alarm.snooze);
    for (const AlarmNumber &number : kAlarmNumbers) {
        const auto value = record.number(number.name).value_or(alarm.*number.value);
        if (value < number.min || value > number.max) return std::nullopt;
        alarm.*number.value = static_cast<int>(value);
    }
    if (find_mistake(alarm)) return std::nullopt;
    return alarm;
}

}  // namespace netbell
