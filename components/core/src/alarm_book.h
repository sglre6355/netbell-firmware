#pragma once

#include <cstdint>
#include <expected>
#include <map>
#include <optional>
#include <vector>

#include "core/alarm.h"
#include "core/ports.h"
#include "core/refusal.h"
#include "core/time_zone.h"

namespace netbell {

// The alarms that are stored in the clock, and when they are due.
class AlarmBook {
public:
    AlarmBook(Storage &storage, std::uint64_t revision_seed);

    std::vector<Alarm> all() const;
    std::uint64_t revision() const { return first_revision_ + changes_; }
    bool same_alarm_since(int id, std::uint64_t revision) const;
    const Alarm *find(int id) const;  // nullptr if there is none

    // Adds an alarm without an ID, or replaces the one with the same ID. Returns the ID.
    std::expected<int, Refusal> put(Alarm alarm, const TimeZone &zone, std::optional<Seconds> now);
    std::expected<void, Refusal> remove(int id);

    // The alarm that has to go off: the latest of those that fell due in the last 5 minutes.
    const Alarm *due(const TimeZone &zone, Seconds now) const;

    // Everything that was due until now is over, whether it went off or not. To be called after every
    // due(), once the alarm that goes off is safely stored.
    void settle(const TimeZone &zone, Seconds now);

    struct Next {
        Seconds moment;
        const Alarm *alarm;
    };
    std::optional<Next> next(const TimeZone &zone, Seconds now) const;

private:
    struct Entry {
        Alarm alarm;
        std::optional<Seconds> settled;  // the last moment that must not go off (again)
        std::uint32_t added = 0;  // change number, zero for alarms loaded at startup

        std::optional<Seconds> settled_at(std::optional<Seconds> now) const;
    };

    bool store(const Entry &entry);

    Storage &storage_;
    std::map<int, Entry> entries_;
    const std::uint64_t first_revision_;
    std::uint32_t changes_ = 0;  // visible changes to all() since startup
};

}  // namespace netbell
