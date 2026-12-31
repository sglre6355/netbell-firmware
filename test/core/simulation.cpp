#include "simulation.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace netbell {
namespace {

const TimeZone kJapan = *TimeZone::parse("JST-9");

Seconds parse_time(const std::string &text) {
    int hour, minute, second;
    REQUIRE(std::sscanf(text.c_str() + 11, "%d:%d:%d", &hour, &minute, &second) == 3);
    return kJapan.utc(*parse_date(text.substr(0, 10)), hour, minute) + second;
}

std::string clock_text(const FakeClock &clock) {
    const std::tm tm = kJapan.local(clock.utc().value_or(0));
    char text[32];
    std::strftime(text, sizeof text, "%Y-%m-%d %H:%M:%S", &tm);
    return text;
}

}  // namespace

std::ostream &operator<<(std::ostream &out, const Rings &rings) {
    for (const Ring &ring : rings) out << "\n  " << ring.start << " for " << ring.seconds << " s";
    return out;
}

void FakeMotor::start(int with_strength) {
    running = true;
    strength = with_strength;
    start_time = clock_text(clock).substr(11);
    start_ms = clock.uptime_ms;
}

void FakeMotor::stop() {
    if (!running) return;
    running = false;
    const double seconds = static_cast<double>(clock.uptime_ms - start_ms) / 1000;
    rings.push_back({start_time, std::round(seconds * 2) / 2});
}

Simulation::Simulation(const std::string &time) {
    set_time(time);
    start();
}

void Simulation::start() {
    // Use a different, reproducible revision seed each boot.
    core = std::make_unique<Core>(Core::Ports{clock, motor, speaker, storage, files, system},
                                  Device{"1a2b", "random", "1.0", "power on", boot_number_++ << 32});
    tick();
}

void Simulation::tick() {
    core->tick(button_down, switch_on);
    if (!core->take_change()) return;
    const View view = core->view();
    idle_ = !view.ringing && !view.active_alarm && view.hint == Hint::None;
}

// Goes on by 20 ms, as the firmware does. While nothing can happen before the next full second, it
// goes there at once, because the tests cover many days.
Millis Simulation::step(Millis longest) {
    if (button_down != old_button_down_ || switch_on != old_switch_on_) quick_steps_ = 5;
    old_button_down_ = button_down;
    old_switch_on_ = switch_on;
    const bool idle = idle_ && !button_down && quick_steps_ == 0;
    if (quick_steps_ > 0) --quick_steps_;

    const Millis to_next_second = 1000 - clock.utc_ms.value_or(clock.uptime_ms) % 1000;
    const Millis length = std::min<Millis>(longest, idle ? to_next_second : 20);
    clock.advance(length);
    tick();
    return length;
}

void Simulation::run(double seconds) {
    for (Millis left = std::llround(seconds * 1000); left > 0;) left -= step(left);
}

void Simulation::run_until(const std::string &time_text) {
    const std::string date = time().substr(0, 11);
    const Seconds end = parse_time(time_text.size() > 10 ? time_text : date + time_text);
    REQUIRE(end >= *clock.utc());
    while (*clock.utc() < end) step(end * 1000 - *clock.utc_ms);
}

std::string Simulation::time() const { return clock_text(clock); }

void Simulation::set_time(const std::string &time) {
    clock.utc_ms = parse_time(time) * 1000;
    if (core) tick();
}

void Simulation::move_time(double seconds) {
    *clock.utc_ms += std::llround(seconds * 1000);
    tick();
}

void Simulation::restart(double seconds_off) {
    motor.stop();
    core.reset();
    clock.advance(std::llround(seconds_off * 1000));
    clock.uptime_ms = 0;
    start();
}

void Simulation::cut_power() {
    motor.stop();
    core.reset();
    clock.uptime_ms = 0;
    clock.utc_ms.reset();
    start();
}

void Simulation::hold(double seconds) {
    button_down = true;
    run(seconds);
    button_down = false;
    run(0.1);
}

void Simulation::turn_switch(bool on) {
    switch_on = on;
    run(0.1);
}

int Simulation::add(const Alarm &alarm) {
    const auto id = core->put_alarm(alarm);
    REQUIRE_MESSAGE(id.has_value(), id.error().reason);
    return *id;
}

Alarm Simulation::alarm(int id) const {
    for (const Alarm &alarm : core->alarms()) {
        if (alarm.id == id) return alarm;
    }
    FAIL("no alarm has this ID");
    return {};
}

Alarm Simulation::at(int hour, int minute) {
    Alarm alarm;
    alarm.hour = hour;
    alarm.minute = minute;
    return alarm;
}

Alarm Simulation::on_weekdays(int hour, int minute, int weekdays) {
    Alarm alarm = at(hour, minute);
    alarm.schedule = Schedule::Weekdays;
    alarm.weekdays = weekdays;
    return alarm;
}

}  // namespace netbell
