#include "alarm_book.h"

#include <algorithm>
#include <string>

#include "alarm_rules.h"

namespace netbell {
namespace {

constexpr Seconds kLatest = 5 * 60;  // an alarm goes off at most this long after it was due
constexpr Seconds kMaxAhead = 3 * 24 * 60 * 60;

std::string key(int id) { return "alarm" + std::to_string(id); }

}  // namespace

std::optional<Seconds> AlarmBook::Entry::settled_at(std::optional<Seconds> now) const {
    // Keep the history until the time is known, then discard it if the clock was too far ahead.
    if (now && settled > *now + kMaxAhead) return std::nullopt;
    return settled;
}

// A 48-bit starting number plus a 32-bit count fits in 15 decimal digits, exact in cJSON and JS.
AlarmBook::AlarmBook(Storage &storage, std::uint64_t revision_seed)
    : storage_(storage), first_revision_(revision_seed & ((1ULL << 48) - 1)) {
    for (int id = 1; id <= kMaxAlarms; ++id) {
        const auto text = storage_.load(key(id));
        if (!text) continue;
        const Record record(*text);
        auto alarm = read_alarm(record);
        if (!alarm) continue;
        alarm->id = id;
        auto settled = record.number("settled");
        if (settled && (*settled < 0 || *settled >= kEndOfCalendar)) settled.reset();
        entries_[id] = {*alarm, settled};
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

bool AlarmBook::same_alarm_since(int id, std::uint64_t revision) const {
    const auto entry = entries_.find(id);
    return entry != entries_.end() && first_revision_ + entry->second.added <= revision &&
           revision <= this->revision();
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

    const Alarm *old = find(alarm.id);
    const bool same_time = old && old->enabled && alarm.enabled && old->schedule == alarm.schedule &&
                           old->hour == alarm.hour && old->minute == alarm.minute;
    if (alarm.schedule != Schedule::Date) alarm.date.reset();
    if (alarm.schedule == Schedule::Once && same_time) alarm.date = old->date;
    if (alarm.schedule != Schedule::Weekdays) {
        alarm.weekdays = 0;
        alarm.paused_until.reset();
    }
    std::optional<Seconds> settled;
    if (now) {
        if (alarm.schedule == Schedule::Once && alarm.enabled && !alarm.date) alarm.date = next_day(alarm, zone, *now);
        settled = last_due(alarm, zone, *now);
        if (alarm.schedule == Schedule::Date && alarm.enabled && settled) {
            return std::unexpected(Refusal{"date"});  // it is over already
        }
    }
    if (alarm.schedule == Schedule::Weekdays && same_time && old->weekdays == alarm.weekdays) {
        // An edit during a clock correction or a power cut must not forget earlier rings.
        settled = std::max(settled, entries_.at(alarm.id).settled_at(now));
    }

    const Entry entry{alarm, settled, old ? entries_.at(alarm.id).added : changes_ + 1};
    if (!store(entry)) return std::unexpected(Refusal{"storage"});
    if (!old || *old != alarm) ++changes_;
    entries_[alarm.id] = entry;
    return alarm.id;
}

std::expected<void, Refusal> AlarmBook::remove(int id) {
    if (!entries_.contains(id)) return std::unexpected(Refusal{"id"});
    if (!storage_.erase(key(id))) return std::unexpected(Refusal{"storage"});
    entries_.erase(id);
    ++changes_;
    return {};
}

const Alarm *AlarmBook::due(const TimeZone &zone, Seconds now) const {
    const Alarm *latest = nullptr;
    Seconds latest_moment = now - kLatest;
    for (const auto &[id, entry] : entries_) {
        if (!entry.alarm.enabled) continue;
        const auto moment = last_due(entry.alarm, zone, now);
        if (!moment || moment <= entry.settled_at(now) || *moment < latest_moment) continue;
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
            ++changes_;
            store(entry);
            continue;
        }
        const auto moment = last_due(alarm, zone, now);
        auto settled = entry.settled_at(now);
        if (alarm.schedule == Schedule::Weekdays) {
            if (moment && *moment >= now - kLatest) settled = std::max(settled, moment);
        } else if (moment && moment > settled) {
            alarm.enabled = false;
            if (alarm.schedule == Schedule::Once) alarm.date.reset();
            ++changes_;
            settled = moment;
        }
        if (settled == entry.settled) continue;
        // Forget a bad timestamp in storage too, before the clock can catch up with it.
        entry.settled = settled;
        store(entry);
    }
}

std::optional<AlarmBook::Next> AlarmBook::next(const TimeZone &zone, Seconds now) const {
    std::optional<Next> next;
    for (const auto &[id, entry] : entries_) {
        if (!entry.alarm.enabled) continue;
        const Seconds after = std::max(now, entry.settled_at(now).value_or(now));
        const auto moment = next_due(entry.alarm, zone, after);
        // As in due(), the highest ID wins a tie. Show the name of the alarm that will ring.
        if (moment && (!next || *moment <= next->moment)) next = {*moment, &entry.alarm};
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
