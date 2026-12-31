#include "active_alarm.h"

#include <algorithm>

#include "alarm_rules.h"

namespace netbell {
namespace {

constexpr Millis kSecond = 1000;
constexpr Seconds kLatest = 5 * 60;  // a ring is made up for at most this long after it was due

}  // namespace

bool ActiveAlarm::start_ring(Millis now) {
    if (rings_done_ == alarm_.rings || now < round_start_ + rings_done_ * period() * kSecond) return false;
    ++rings_done_;
    return true;
}

bool ActiveAlarm::is_over(Millis now) const {
    const Seconds last_ring = (alarm_.rings - 1) * period();
    return rings_done_ == alarm_.rings && now >= round_start_ + (last_ring + alarm_.ring_seconds) * kSecond;
}

std::optional<int> ActiveAlarm::snooze_minutes(Millis now) const {
    if (!alarm_.snooze || snoozes_used_ >= alarm_.snoozes || snooze_left(now)) return std::nullopt;
    return alarm_.snooze_minutes;
}

bool ActiveAlarm::start_snooze(Millis now) {
    if (!snooze_minutes(now)) return false;
    ++snoozes_used_;
    rings_done_ = 0;
    round_start_ = now + alarm_.snooze_minutes * 60 * kSecond;
    return true;
}

std::optional<Millis> ActiveAlarm::snooze_left(Millis now) const {
    return now < round_start_ ? std::optional(round_start_ - now) : std::nullopt;
}

Seconds ActiveAlarm::round_start(Millis now, Seconds utc) const {
    return utc + (round_start_ - now) / kSecond;
}

std::string ActiveAlarm::save(Millis now, Seconds utc) const {
    Record record;
    write(alarm_, record);
    record.set("id", alarm_.id);
    record.set("round_start", round_start(now, utc));
    record.set("rings_done", rings_done_);
    record.set("snoozes_used", snoozes_used_);
    return record.str();
}

std::optional<ActiveAlarm> ActiveAlarm::resume(const std::string &text, Millis now, Seconds utc) {
    const Record record(text);
    const auto alarm = read_alarm(record);
    const auto round_start = record.number("round_start");
    const auto id = record.number("id");
    const auto rings = record.number("rings_done");
    const auto snoozes = record.number("snoozes_used");
    // Validate before narrowing or walking the list of missed rings. Zero completed rings is
    // possible only while snoozing. A damaged record must never cause a replay at startup.
    if (!alarm || !round_start || *round_start < 0 || *round_start >= kEndOfCalendar ||
        !id || *id < 1 || *id > kMaxAlarms || !rings || *rings < 0 || *rings >= alarm->rings ||
        !snoozes || *snoozes < 0 || *snoozes > alarm->snoozes || (*rings == 0 && *snoozes == 0)) {
        return std::nullopt;
    }

    ActiveAlarm active(*alarm, now);
    active.alarm_.id = static_cast<int>(*id);
    active.rings_done_ = static_cast<int>(*rings);
    active.snoozes_used_ = static_cast<int>(*snoozes);

    // Rings that were due too long ago are left out. A later one that was missed starts now.
    const auto next_ring = [&] { return *round_start + active.rings_done_ * active.period(); };
    while (active.rings_done_ < alarm->rings && next_ring() < utc - kLatest) ++active.rings_done_;
    if (active.rings_done_ >= alarm->rings) return std::nullopt;

    // If the time was set back meanwhile, the wait is still no longer than usual.
    const Seconds longest = active.rings_done_ == 0 ? alarm->snooze_minutes * 60 : active.period();
    const Seconds wait = std::clamp<Seconds>(next_ring() - utc, 0, longest);
    active.round_start_ = now + (wait - active.rings_done_ * active.period()) * kSecond;
    return active;
}

}  // namespace netbell
