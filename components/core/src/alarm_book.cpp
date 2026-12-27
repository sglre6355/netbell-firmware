#include "alarm_book.h"

#include <string>

#include "alarm_rules.h"

namespace netbell {
namespace {

constexpr Seconds kLatest = 5 * 60;  // an alarm goes off at most this long after it was due

std::string key(int id) { return "alarm" + std::to_string(id); }

}  // namespace

AlarmBook::AlarmBook(Storage &storage) : storage_(storage) {
    for (int id = 1; id <= kMaxAlarms; ++id) {
        const auto text = storage_.load(key(id));
        if (!text) continue;
        const Record record(*text);
        auto alarm = read_alarm(record);
        if (!alarm) continue;
        alarm->id = id;
        entries_[id] = {*alarm, record.number("settled")};
    }
}

std::vector<Alarm> AlarmBook::all() const {
    std::vector<Alarm> alarms;
    for (const auto &[id, entry] : entries_) alarms.push_back(entry.alarm);
    return alarms;
}

const Alarm *AlarmBook::find(int id) const {
    const auto entry = entries_.find(id);
    return entry == entries_.end() ? nullptr : &entry->second.alarm;
}

std::expected<int, Refusal> AlarmBook::put(Alarm alarm, const TimeZone &zone, std::optional<Seconds> now) {
    if (const char *field = find_mistake(alarm)) return std::unexpected(Refusal{field});
    if (alarm.id == 0) {
        do {
            if (++alarm.id > kMaxAlarms) return std::unexpected(Refusal{"full"});
        } while (entries_.contains(alarm.id));
    } else if (!entries_.contains(alarm.id)) {
        return std::unexpected(Refusal{"id"});
    }

    if (alarm.schedule != Schedule::Date) alarm.date.reset();
    if (alarm.schedule != Schedule::Weekdays) {
        alarm.weekdays = 0;
        alarm.paused_until.reset();
    }
    std::optional<Seconds> settled;
    if (now) {
        if (alarm.schedule == Schedule::Once && alarm.enabled) alarm.date = next_day(alarm, zone, *now);
        settled = last_due(alarm, zone, *now);
        if (alarm.schedule == Schedule::Date && alarm.enabled && settled) {
            return std::unexpected(Refusal{"date"});  // it is over already
        }
    }
    const auto old = entries_.find(alarm.id);
    if (alarm.schedule == Schedule::Weekdays && old != entries_.end() && old->second.settled > now) {
        settled = old->second.settled;  // the time was set back, or it is unknown, which compares as less
    }

    const Entry entry{alarm, settled};
    if (!store(entry)) return std::unexpected(Refusal{"storage"});
    entries_[alarm.id] = entry;
    return alarm.id;
}

std::expected<void, Refusal> AlarmBook::remove(int id) {
    if (entries_.erase(id) == 0) return std::unexpected(Refusal{"id"});
    storage_.erase(key(id));
    return {};
}

const Alarm *AlarmBook::due(const TimeZone &zone, Seconds now) const {
    const Alarm *latest = nullptr;
    Seconds latest_moment = now - kLatest;
    for (const auto &[id, entry] : entries_) {
        if (!entry.alarm.enabled) continue;
        const auto moment = last_due(entry.alarm, zone, now);
        if (!moment || moment == entry.settled || *moment < latest_moment) continue;
        latest = &entry.alarm;
        latest_moment = *moment;
    }
    return latest;
}

void AlarmBook::settle(const TimeZone &zone, Seconds now) {
    for (auto &[id, entry] : entries_) {
        Alarm &alarm = entry.alarm;
        if (!alarm.enabled) continue;
        if (alarm.schedule == Schedule::Once && !alarm.date) {
            // It was set while the time was unknown.
            alarm.date = next_day(alarm, zone, now);
            store(entry);
            continue;
        }
        const auto moment = last_due(alarm, zone, now);
        if (!moment || moment == entry.settled) continue;
        if (alarm.schedule != Schedule::Weekdays) {
            alarm.enabled = false;
            if (alarm.schedule == Schedule::Once) alarm.date.reset();
        } else if (*moment < now - kLatest) {
            continue;  // too old to go off, so there is nothing to remember
        }
        entry.settled = moment;
        store(entry);
    }
}

std::optional<AlarmBook::Next> AlarmBook::next(const TimeZone &zone, Seconds now) const {
    std::optional<Next> next;
    for (const auto &[id, entry] : entries_) {
        if (!entry.alarm.enabled) continue;
        auto moment = next_due(entry.alarm, zone, now);
        if (moment && moment == entry.settled) moment = next_due(entry.alarm, zone, *moment);
        if (moment && (!next || *moment < next->moment)) next = {*moment, &entry.alarm};
    }
    return next;
}

bool AlarmBook::store(const Entry &entry) {
    Record record;
    write(entry.alarm, record);
    if (entry.settled) record.set("settled", *entry.settled);
    return storage_.save(key(entry.alarm.id), record.str());
}

}  // namespace netbell
