#pragma once

#include <optional>
#include <string>

#include "core/alarm.h"
#include "core/ports.h"

namespace netbell {

// An alarm from its first ring until its last ring or snooze is over.
//
// It rings in rounds. The first round starts when the alarm goes off, and every snooze ends with a new
// one. It runs on the uptime, so that a change of the time does not stretch a snooze.
class ActiveAlarm {
public:
    ActiveAlarm(Alarm alarm, Millis now) : alarm_(std::move(alarm)), round_start_(now) {}

    const Alarm &alarm() const { return alarm_; }

    // True if a ring has to start now. It counts as done from then on.
    bool start_ring(Millis now);
    bool is_over(Millis now) const;

    // A snooze cannot be extended while it is running.
    std::optional<int> snooze_minutes(Millis now) const;
    bool start_snooze(Millis now);

    // How long the snooze still lasts, or empty if there is none
    std::optional<Millis> snooze_left(Millis now) const;

    // To carry on after a restart. The start of the round tells whether the text is still up to date.
    std::string save(Millis now, Seconds utc) const;
    Seconds round_start(Millis now, Seconds utc) const;
    static std::optional<ActiveAlarm> resume(const std::string &text, Millis now, Seconds utc);

private:
    Seconds period() const { return alarm_.ring_seconds + alarm_.pause_seconds; }

    Alarm alarm_;
    Millis round_start_;  // in the future during a snooze
    int rings_done_ = 0;
    int snoozes_used_ = 0;
};

}  // namespace netbell
