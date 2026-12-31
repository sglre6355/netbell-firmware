// Every rule of docs/alarms.md, in the same order.

#include "simulation.h"

namespace netbell {
namespace {

constexpr int kMonday = 1 << 1;
constexpr int kTuesday = 1 << 2;
constexpr int kWednesday = 1 << 3;

const char *refusal(Simulation &sim, const Alarm &alarm) {
    const auto result = sim.core->put_alarm(alarm);
    return result ? "none" : result.error().reason;
}

// Five rings of 30 seconds with 30 seconds between them
Rings default_rings(const std::string &hour_and_first_minute) {
    const int minute = std::stoi(hour_and_first_minute.substr(3));
    Rings rings;
    for (int i = 0; i < 5; ++i) {
        char start[16];
        std::snprintf(start, sizeof start, "%s:%02d:00", hour_and_first_minute.substr(0, 2).c_str(), minute + i);
        rings.push_back({start, 30});
    }
    return rings;
}

// Brings an alarm with the defaults into one of its states.
enum class State { Rings, Rests, Snoozes };
constexpr State kStates[] = {State::Rings, State::Rests, State::Snoozes};
void start_alarm(Simulation &sim, State state) {
    sim.add(Simulation::at(7, 0));
    sim.run_until("07:00:10");
    if (state == State::Rests) sim.run_until("07:00:40");
    if (state == State::Snoozes) sim.press();
    CHECK(sim.core->view().ringing == (state == State::Rings));
    CHECK(sim.core->view().snooze_until.has_value() == (state == State::Snoozes));
    sim.run(1);
}

}  // namespace

TEST_SUITE_BEGIN("alarm fields");

TEST_CASE("a new alarm has the documented defaults") {
    Simulation sim;
    const Alarm alarm = sim.alarm(sim.add(Simulation::at(7, 0)));
    CHECK(alarm.enabled);
    CHECK(alarm.name == "");
    CHECK(alarm.schedule == Schedule::Once);
    CHECK_FALSE(alarm.paused_until);
    CHECK(alarm.ring_seconds == 30);
    CHECK(alarm.pause_seconds == 30);
    CHECK(alarm.rings == 5);
    CHECK(alarm.snooze);
    CHECK(alarm.snooze_minutes == 5);
    CHECK(alarm.snoozes == 3);
}

TEST_CASE("the clock holds up to 50 alarms") {
    Simulation sim;
    for (int i = 1; i <= 50; ++i) CHECK(sim.add(Simulation::at(7, 0)) == i);
    CHECK(refusal(sim, Simulation::at(7, 0)) == std::string("full"));
    CHECK(sim.core->alarms().size() == 50);

    REQUIRE(sim.core->remove_alarm(20));
    CHECK(sim.add(Simulation::at(8, 0)) == 20);

    sim.restart();
    CHECK(sim.core->alarms().size() == 50);
    CHECK(sim.alarm(20).hour == 8);
}

TEST_CASE("the time must be set") {
    Simulation sim;
    CHECK(refusal(sim, Alarm{}) == std::string("hour"));
}

TEST_CASE("values outside their limits are refused") {
    Simulation sim;
    for (const AlarmNumber &number : kAlarmNumbers) {
        CAPTURE(std::string(number.name));
        for (const int value : {number.min, number.max}) {
            Alarm alarm = Simulation::at(7, 0);
            alarm.*number.value = value;
            CHECK(refusal(sim, alarm) == std::string("none"));
        }
        for (const int value : {number.min - 1, number.max + 1}) {
            Alarm alarm = Simulation::at(7, 0);
            alarm.*number.value = value;
            CHECK(refusal(sim, alarm) == std::string(number.name));
        }
    }
}

TEST_CASE("the limits are those of the documentation") {
    const auto limits = [](const std::string &name) {
        for (const AlarmNumber &number : kAlarmNumbers) {
            if (number.name == name) return std::pair(number.min, number.max);
        }
        return std::pair(0, 0);
    };
    CHECK(limits("ring_seconds") == std::pair(1, 30));
    CHECK(limits("pause_seconds") == std::pair(5, 60));
    CHECK(limits("rings") == std::pair(1, 20));
    CHECK(limits("snooze_minutes") == std::pair(1, 30));
    CHECK(limits("snoozes") == std::pair(1, 10));
}

TEST_CASE("a name has up to 32 characters of any language") {
    Simulation sim;
    const auto name = [&](const std::string &text) {
        Alarm alarm = Simulation::at(7, 0);
        alarm.name = text;
        return std::string(refusal(sim, alarm));
    };
    std::string kanji;
    for (int i = 0; i < 32; ++i) kanji += "鐘";
    CHECK(name(kanji) == "none");
    CHECK(name(kanji + "x") == "name");
    CHECK(name(std::string(32, 'x')) == "none");
    CHECK(name(std::string(33, 'x')) == "name");
    CHECK(name("two\nlines") == "name");
    CHECK(name("\xE9\x90") == "name");  // half a character
    CHECK(name("\xC0\xAF") == "name");  // a longer form of "/" than allowed
}

TEST_CASE("a weekday alarm needs a weekday, and a date alarm a date") {
    Simulation sim;
    CHECK(refusal(sim, Simulation::on_weekdays(7, 0, 0)) == std::string("weekdays"));
    CHECK(refusal(sim, Simulation::on_weekdays(7, 0, 1 << 7)) == std::string("weekdays"));
    Alarm alarm = Simulation::at(7, 0);
    alarm.schedule = Schedule::Date;
    CHECK(refusal(sim, alarm) == std::string("date"));
}

TEST_CASE("only an alarm that exists can be changed or removed") {
    Simulation sim;
    Alarm alarm = Simulation::at(7, 0);
    alarm.id = 3;
    CHECK(refusal(sim, alarm) == std::string("id"));
    CHECK_FALSE(sim.core->remove_alarm(3));
}

TEST_CASE("all fields survive a restart") {
    Simulation sim;
    Alarm alarm = Simulation::on_weekdays(23, 59, kMonday | kTuesday);
    alarm.enabled = false;
    alarm.name = "朝 = 7時";
    alarm.paused_until = Date{2027, 1, 4};
    alarm.ring_seconds = 1;
    alarm.pause_seconds = 60;
    alarm.rings = 20;
    alarm.snooze = false;
    alarm.snooze_minutes = 30;
    alarm.snoozes = 10;
    alarm.id = sim.add(alarm);

    Alarm dated = Simulation::at(0, 0);
    dated.schedule = Schedule::Date;
    dated.date = Date{2027, 2, 28};
    dated.id = sim.add(dated);

    sim.restart();
    CHECK(sim.alarm(alarm.id) == alarm);
    CHECK(sim.alarm(dated.id) == dated);
}

TEST_CASE("a change that cannot be stored is refused and has no effect") {
    Simulation sim;
    const int id = sim.add(Simulation::at(7, 0));
    sim.storage.works = false;
    Alarm alarm = sim.alarm(id);
    alarm.hour = 9;
    CHECK(refusal(sim, alarm) == std::string("storage"));
    CHECK(refusal(sim, Simulation::at(8, 0)) == std::string("storage"));
    CHECK(sim.alarm(id).hour == 7);
    CHECK(sim.core->alarms().size() == 1);
}

TEST_SUITE_END();
TEST_SUITE_BEGIN("schedules");

TEST_CASE("once means the next time the clock shows that time") {
    Simulation sim("2026-12-31 06:59:59");
    CHECK(sim.alarm(sim.add(Simulation::at(7, 0))).date == Date{2026, 12, 31});
    sim.run(1);
    REQUIRE(sim.time() == "2026-12-31 07:00:00");
    CHECK(sim.alarm(sim.add(Simulation::at(7, 0))).date == Date{2027, 1, 1});
    CHECK(sim.alarm(sim.add(Simulation::at(6, 30))).date == Date{2027, 1, 1});
    CHECK(sim.alarm(sim.add(Simulation::at(7, 1))).date == Date{2026, 12, 31});
}

TEST_CASE("the date of a once alarm is worked out again when it is switched on") {
    Simulation sim;
    Alarm alarm = Simulation::at(7, 0);
    alarm.enabled = false;
    const int id = sim.add(alarm);
    CHECK_FALSE(sim.alarm(id).date);

    sim.set_time("2026-12-30 12:00:00");
    sim.run(1);
    alarm = sim.alarm(id);
    alarm.enabled = true;
    sim.add(alarm);
    CHECK(sim.alarm(id).date == Date{2026, 12, 31});
}

TEST_CASE("a missed once alarm does not go off a day later") {
    Simulation sim;
    const int id = sim.add(Simulation::at(7, 0));
    sim.cut_power();
    sim.set_time("2026-12-28 07:30:00");
    sim.run_until("2026-12-29 07:30:00");
    CHECK(sim.rings().empty());
    CHECK_FALSE(sim.alarm(id).enabled);
}

TEST_CASE("a once alarm that is set while the time is unknown gets its date later") {
    Simulation sim;
    sim.cut_power();
    const int id = sim.add(Simulation::at(7, 0));
    CHECK_FALSE(sim.alarm(id).date);
    sim.run(60);
    sim.set_time("2026-12-28 07:00:30");
    sim.run(1);
    CHECK(sim.alarm(id).date == Date{2026, 12, 29});
    sim.restart();
    CHECK(sim.alarm(id).date == Date{2026, 12, 29});
    CHECK(sim.rings().empty());
}

TEST_CASE("a once alarm turns itself off after it was due") {
    Simulation sim;
    const int id = sim.add(Simulation::at(7, 0));
    sim.run_until("07:10:00");
    CHECK(sim.rings() == default_rings("07:00"));
    CHECK_FALSE(sim.alarm(id).enabled);
    sim.run_until("2026-12-29 07:10:00");
    CHECK(sim.rings().empty());
}

TEST_CASE("a date alarm goes off on that day only and turns itself off") {
    Simulation sim;
    Alarm alarm = Simulation::at(7, 0);
    alarm.schedule = Schedule::Date;
    alarm.date = Date{2026, 12, 30};
    const int id = sim.add(alarm);
    sim.run_until("2026-12-30 06:59:59");
    CHECK(sim.rings().empty());
    CHECK(sim.alarm(id).enabled);
    sim.run_until("07:10:00");
    CHECK(sim.rings() == default_rings("07:00"));
    CHECK_FALSE(sim.alarm(id).enabled);
    CHECK(sim.alarm(id).date == Date{2026, 12, 30});
}

TEST_CASE("a date alarm in the past cannot be switched on") {
    Simulation sim;
    Alarm alarm = Simulation::at(5, 59);
    alarm.schedule = Schedule::Date;
    alarm.date = Date{2026, 12, 28};
    CHECK(refusal(sim, alarm) == std::string("date"));
    alarm.enabled = false;
    CHECK(refusal(sim, alarm) == std::string("none"));
    alarm.enabled = true;
    alarm.minute = 0;
    alarm.hour = 7;
    CHECK(refusal(sim, alarm) == std::string("none"));
}

TEST_CASE("a weekday alarm goes off on its days, week after week") {
    Simulation sim;
    Alarm alarm = Simulation::on_weekdays(7, 0, kMonday | kWednesday);
    alarm.rings = 1;
    const int id = sim.add(alarm);
    for (const std::string day : {"2026-12-28", "2026-12-30", "2027-01-04", "2027-01-06"}) {
        CAPTURE(day);
        sim.run_until(day + " 06:59:59");
        CHECK(sim.rings().empty());
        sim.run_until(day + " 07:01:00");
        CHECK(sim.rings() == Rings{{"07:00:00", 30}});
    }
    CHECK(sim.alarm(id).enabled);
}

TEST_CASE("every weekday bit stands for the right day") {
    Simulation sim;
    for (int day = 0; day < 7; ++day) sim.add(Simulation::on_weekdays(12, day, 1 << day));
    for (int day = 0; day < 7; ++day) {
        const auto next = sim.core->view().next_alarm;
        REQUIRE(next);
        CHECK(next->when.tm_min == next->when.tm_wday);
        CHECK(next->when.tm_mday == (28 + day - 1) % 31 + 1);
        sim.move_time(24 * 3600);
        sim.run(1);
    }
}

TEST_CASE("edits, deletion and a zone change immediately replace the next alarm") {
    Simulation sim;
    auto alarm = Simulation::on_weekdays(6, 30);
    alarm.id = sim.add(alarm);
    sim.run(1);
    CHECK(sim.core->may_restart(true));
    alarm.minute = 5;
    alarm.name = "soon";
    sim.add(alarm);
    REQUIRE(sim.core->view().next_alarm);
    CHECK(sim.core->view().next_alarm->name == "soon");
    CHECK_FALSE(sim.core->may_restart(true));

    auto settings = sim.core->settings();
    settings.time_zone = "UTC0";
    REQUIRE(sim.core->change_settings(settings));
    CHECK(sim.core->may_restart(true));
    sim.set_time("2026-12-28 15:05:00");
    CHECK(sim.motor.running);
    REQUIRE(sim.core->remove_alarm(alarm.id));
    CHECK_FALSE(sim.core->view().next_alarm);
    CHECK(sim.core->may_restart(true));
}

TEST_CASE("reading status before a tick cannot consume a due alarm") {
    Simulation sim;
    sim.add(Simulation::on_weekdays(6, 1));
    sim.run(1);
    sim.clock.advance(59000);
    const auto next = sim.core->view().next_alarm;
    REQUIRE(next);
    CHECK(next->when.tm_mday == 29);
    sim.run(0.02);
    CHECK(sim.motor.running);
}

TEST_CASE("a paused alarm skips every day before the date and then carries on") {
    Simulation sim;
    Alarm alarm = Simulation::on_weekdays(7, 0);
    alarm.rings = 1;
    alarm.paused_until = Date{2026, 12, 31};
    sim.add(alarm);
    CHECK(sim.core->view().next_alarm->when.tm_mday == 31);
    sim.run_until("2026-12-31 06:59:59");
    CHECK(sim.rings().empty());
    sim.run_until("2027-01-02 06:00:00");
    CHECK(sim.rings() == Rings{{"07:00:00", 30}, {"07:00:00", 30}});
}

TEST_CASE("only weekday alarms can be paused") {
    Simulation sim;
    Alarm alarm = Simulation::at(7, 0);
    alarm.paused_until = Date{2027, 1, 10};
    const int id = sim.add(alarm);
    CHECK_FALSE(sim.alarm(id).paused_until);
    sim.run_until("07:10:00");
    CHECK(sim.rings() == default_rings("07:00"));
}

TEST_SUITE_END();
TEST_SUITE_BEGIN("active alarm");

TEST_CASE("with the defaults it rings for 30 seconds, rests for 30 seconds and gives up after five rings") {
    Simulation sim;
    Alarm alarm = Simulation::at(7, 0);
    alarm.name = "起床";
    sim.add(alarm);
    sim.run_until("06:59:59");
    CHECK_FALSE(sim.core->view().active_alarm);
    sim.run_until("07:00:00");
    CHECK(sim.core->view().active_alarm == "起床");
    CHECK(sim.core->view().ringing);
    sim.run_until("07:00:45");
    CHECK(sim.core->view().active_alarm == "起床");
    CHECK_FALSE(sim.core->view().ringing);
    sim.run_until("07:04:29");
    CHECK(sim.core->view().active_alarm);
    sim.run_until("07:04:31");
    CHECK_FALSE(sim.core->view().active_alarm);
    sim.run_until("08:00:00");
    CHECK(sim.rings() == default_rings("07:00"));
}

TEST_CASE("ring length, pause and number of rings follow the alarm") {
    Simulation sim;
    Alarm alarm = Simulation::at(7, 0);
    alarm.ring_seconds = 3;
    alarm.pause_seconds = 7;
    alarm.rings = 3;
    sim.add(alarm);
    sim.run_until("08:00:00");
    CHECK(sim.rings() == Rings{{"07:00:00", 3}, {"07:00:10", 3}, {"07:00:20", 3}});
}

TEST_CASE("a press while it rings stops the bell at once and starts the snooze") {
    Simulation sim;
    sim.add(Simulation::at(7, 0));
    sim.run_until("07:00:10");
    sim.press();
    CHECK_FALSE(sim.motor.running);
    CHECK(sim.rings() == Rings{{"07:00:00", 10}});
    REQUIRE(sim.core->view().snooze_until);
    CHECK(sim.core->view().active_alarm);

    const std::tm end = *sim.core->view().snooze_until;
    CHECK(end.tm_hour == 7);
    CHECK(end.tm_min == 5);
    CHECK(end.tm_sec == 10);
    sim.run_until("07:05:09");
    CHECK(sim.rings().empty());
    sim.run_until("07:20:00");  // with the full number of rings
    CHECK(sim.rings() ==
          Rings{{"07:05:10", 30}, {"07:06:10", 30}, {"07:07:10", 30}, {"07:08:10", 30}, {"07:09:10", 30}});
    CHECK_FALSE(sim.core->view().active_alarm);
}

TEST_CASE("a press while it rests starts the snooze") {
    Simulation sim;
    sim.add(Simulation::at(7, 0));
    sim.run_until("07:01:45");
    sim.press();
    CHECK(sim.core->view().snooze_until);
    sim.rings();
    sim.run_until("07:07:16");
    CHECK(sim.rings() == Rings{{"07:06:45", 30}});
}

TEST_CASE("without a snooze a press ends the alarm") {
    Simulation sim;
    Alarm alarm = Simulation::at(7, 0);
    alarm.snooze = false;
    sim.add(alarm);
    sim.run_until("07:00:10");
    sim.press();
    CHECK_FALSE(sim.core->view().active_alarm);
    sim.run_until("08:00:00");
    CHECK(sim.rings() == Rings{{"07:00:00", 10}});
}

TEST_CASE("with no snooze left a press ends the alarm") {
    Simulation sim;
    Alarm alarm = Simulation::at(7, 0);
    alarm.snoozes = 2;
    alarm.snooze_minutes = 1;
    sim.add(alarm);
    sim.run_until("07:00:10");
    sim.press();
    CHECK(sim.core->view().snooze_until);
    sim.run_until("07:01:20");
    sim.press();
    CHECK(sim.core->view().snooze_until);
    sim.run_until("07:02:30");
    sim.press();
    CHECK_FALSE(sim.core->view().active_alarm);
    sim.run_until("08:00:00");
    CHECK(sim.rings() == Rings{{"07:00:00", 10}, {"07:01:10", 10}, {"07:02:20", 10}});
}

TEST_CASE("a press during a snooze lets the snooze go on") {
    Simulation sim;
    sim.add(Simulation::at(7, 0));
    sim.run_until("07:00:10");
    sim.press();
    sim.run_until("07:02:00");
    sim.press();
    CHECK(sim.core->view().snooze_until->tm_min == 5);
    CHECK(sim.core->view().snooze_until->tm_sec == 10);
    sim.run_until("07:05:41");
    CHECK(sim.rings() == Rings{{"07:00:00", 10}, {"07:05:10", 30}});
}

TEST_CASE("holding the button for 3 seconds ends the alarm at any time") {
    for (const State state : kStates) {
        CAPTURE(static_cast<int>(state));
        Simulation sim;
        start_alarm(sim, state);
        sim.button_down = true;
        sim.run(2.9);
        CHECK(sim.core->view().active_alarm);
        sim.run(0.2);
        CHECK_FALSE(sim.core->view().active_alarm);
        sim.rings();
        sim.run(40);  // going on holding starts neither setup mode nor a reset
        CHECK(sim.core->view().hint == Hint::None);
        sim.button_down = false;
        sim.run_until("08:00:00");
        CHECK_FALSE(sim.core->view().setup_mode);
        CHECK(sim.rings().empty());
    }
}

TEST_CASE("switching the slide switch off ends the alarm at any time") {
    for (const State state : kStates) {
        CAPTURE(static_cast<int>(state));
        Simulation sim;
        start_alarm(sim, state);
        sim.turn_switch(false);
        CHECK_FALSE(sim.motor.running);
        CHECK_FALSE(sim.core->view().active_alarm);
        sim.turn_switch(true);
        sim.rings();
        sim.run_until("08:00:00");
        CHECK(sim.rings().empty());
    }
}

TEST_CASE("the command stop ends the alarm at any time") {
    for (const State state : kStates) {
        CAPTURE(static_cast<int>(state));
        Simulation sim;
        start_alarm(sim, state);
        sim.core->ring_command("stop");
        CHECK_FALSE(sim.motor.running);
        CHECK_FALSE(sim.core->view().active_alarm);
        sim.run(1);
        sim.rings();
        sim.run_until("08:00:00");
        CHECK(sim.rings().empty());
    }
}

TEST_CASE("an alarm that is switched off or removed ends if it is active") {
    Simulation sim;
    const int id = sim.add(Simulation::on_weekdays(7, 0));
    sim.run_until("07:00:10");
    SUBCASE("removed") { REQUIRE(sim.core->remove_alarm(id)); }
    SUBCASE("switched off") {
        Alarm alarm = sim.alarm(id);
        alarm.enabled = false;
        sim.add(alarm);
    }
    SUBCASE("removed before the time is known after a power cut") {
        sim.cut_power();
        REQUIRE(sim.core->remove_alarm(id));
        sim.set_time("2026-12-28 07:00:30");
    }
    sim.run(0.1);
    CHECK_FALSE(sim.core->view().active_alarm);
    sim.rings();
    sim.run_until("08:00:00");
    CHECK(sim.rings().empty());
}

TEST_CASE("other changes leave an active alarm as it is") {
    Simulation sim;
    const int id = sim.add(Simulation::at(7, 0));
    const int other = sim.add(Simulation::at(9, 0));
    sim.run_until("07:00:10");
    Alarm alarm = sim.alarm(id);  // it is off by now, because it was set for once
    alarm.rings = 1;
    alarm.name = "x";
    sim.add(alarm);
    REQUIRE(sim.core->remove_alarm(other));
    sim.run_until("08:00:00");
    CHECK(sim.rings() == default_rings("07:00"));
}

TEST_SUITE_END();
TEST_SUITE_BEGIN("alarm rules");

TEST_CASE("another alarm that falls due replaces the active one") {
    Simulation sim;
    Alarm first = Simulation::at(7, 0);
    first.name = "first";
    sim.add(first);
    Alarm second = Simulation::at(7, 2);
    second.name = "second";
    second.rings = 1;
    second.ring_seconds = 5;
    sim.add(second);

    SUBCASE("while it rings") {
        sim.run_until("07:02:01");
        CHECK(sim.core->view().active_alarm == "second");
        sim.run_until("08:00:00");
        CHECK(sim.rings() == Rings{{"07:00:00", 30}, {"07:01:00", 30}, {"07:02:00", 5}});
    }
    SUBCASE("and its snooze") {
        sim.run_until("07:00:10");
        sim.press();
        sim.run_until("07:02:01");
        CHECK(sim.core->view().active_alarm == "second");
        CHECK_FALSE(sim.core->view().snooze_until);
        sim.run_until("08:00:00");
        CHECK(sim.rings() == Rings{{"07:00:00", 10}, {"07:02:00", 5}});
    }
}

TEST_CASE("of alarms due together only the one shown as next becomes active") {
    Simulation sim("2026-12-28 06:59:55");
    Alarm alarm = Simulation::at(7, 0);
    alarm.name = "first";
    const int first = sim.add(alarm);
    alarm.name = "second";
    const int second = sim.add(alarm);
    REQUIRE(sim.core->view().next_alarm);
    CHECK(sim.core->view().next_alarm->name == "second");
    sim.run(2);  // after the schedule is cached
    REQUIRE(sim.core->view().next_alarm);
    CHECK(sim.core->view().next_alarm->name == "second");
    sim.run_until("07:00:01");
    CHECK(sim.core->view().active_alarm == "second");
    sim.run_until("08:00:00");
    CHECK(sim.rings() == default_rings("07:00"));
    CHECK_FALSE(sim.alarm(first).enabled);
    CHECK_FALSE(sim.alarm(second).enabled);
}

TEST_CASE("an alarm goes off only once for each time it is due, even if the clock is moved") {
    Simulation sim;
    Alarm alarm = Simulation::on_weekdays(7, 0);
    alarm.rings = 1;
    alarm.ring_seconds = 5;
    alarm.id = sim.add(alarm);

    SUBCASE("back over the alarm by a little") {
        sim.run_until("07:00:02");
        sim.move_time(-4);
        sim.run_until("07:30:00");
        CHECK(sim.rings().size() == 1);
    }
    SUBCASE("back by an hour") {
        sim.run_until("07:10:00");
        sim.move_time(-3600);
        CHECK(sim.core->view().next_alarm->when.tm_mday == 29);
        sim.run_until("07:30:00");
        CHECK(sim.rings().size() == 1);
    }
    SUBCASE("back and forth") {
        sim.run_until("07:00:02");
        for (int i = 0; i < 10; ++i) {
            sim.move_time(i % 2 ? 10 : -10);
            sim.run(1);
        }
        sim.run_until("07:30:00");
        CHECK(sim.rings().size() == 1);
    }
    SUBCASE("forward over the alarm") {
        sim.run_until("06:59:50");
        sim.move_time(60);
        sim.run(20);
        CHECK(sim.rings() == Rings{{"07:00:50", 5}});
    }
    SUBCASE("back over the alarm and a restart") {
        sim.run_until("07:00:20");
        sim.move_time(-40);
        sim.restart();
        sim.run_until("07:30:00");
        CHECK(sim.rings().size() == 1);
    }
    SUBCASE("back over the alarm, and the alarm is changed then") {
        sim.run_until("07:00:20");
        sim.move_time(-40);
        alarm.name = "x";
        sim.add(alarm);
        sim.run_until("07:30:00");
        CHECK(sim.rings().size() == 1);
    }
    SUBCASE("lost in a power cut, and the alarm is changed before it is known again") {
        sim.run_until("07:00:20");
        sim.cut_power();
        alarm.name = "x";
        sim.add(alarm);
        sim.set_time("2026-12-28 07:02:00");
        sim.run_until("07:30:00");
        CHECK(sim.rings().size() == 1);
    }
    sim.rings();
    sim.run_until("2026-12-29 06:59:00");
    CHECK(sim.rings().empty());
    sim.run_until("07:01:00");
    CHECK(sim.rings() == Rings{{"07:00:00", 5}});
}

TEST_CASE("a multi-day correction cannot replay a weekday alarm or hide the next real one") {
    Simulation sim;
    const int id = sim.add(Simulation::on_weekdays(7, 0));
    for (const auto day : {"2026-12-28", "2026-12-29"}) {
        sim.set_time(std::string(day) + " 07:00:00");
        REQUIRE(sim.motor.running);
        sim.core->stop();
    }
    sim.set_time("2026-12-28 06:59:00");
    sim.restart();
    const auto next = sim.core->view().next_alarm;
    REQUIRE(next);
    CHECK(next->when.tm_mday == 30);
    CHECK(sim.core->may_restart(true));
    sim.run(60);
    CHECK_FALSE(sim.motor.running);

    SUBCASE("the following day is already settled too") {
        sim.set_time("2026-12-29 07:00:00");
        CHECK_FALSE(sim.motor.running);
        sim.set_time("2026-12-30 07:00:00");
        CHECK(sim.motor.running);
    }
    SUBCASE("a new time starts a new schedule") {
        auto alarm = sim.alarm(id);
        alarm.minute = 1;
        sim.add(alarm);
        sim.run(60);
        CHECK(sim.motor.running);
    }
}

TEST_CASE("a year on a fast clock cannot silence a daily alarm after the time is corrected") {
    enum class Action { Ring, Add, Edit };
    for (const auto action : {Action::Ring, Action::Add, Action::Edit}) {
        for (const bool restart : {false, true}) {
            CAPTURE(action);
            CAPTURE(restart);
            Simulation sim("2026-12-28 06:50:00");
            const auto correct_time = sim.clock.utc_ms;
            Alarm alarm = Simulation::on_weekdays(7, 0);
            if (action == Action::Ring) sim.add(alarm);
            if (action == Action::Edit) alarm.id = sim.add(Simulation::on_weekdays(8, 0));
            sim.set_time("2027-12-28 07:00:00");
            if (action == Action::Ring) {
                REQUIRE(sim.motor.running);
                sim.core->stop();
            } else {
                sim.add(alarm);
            }
            sim.clock.utc_ms = correct_time;  // a read before the first tick after the correction
            REQUIRE(sim.core->view().next_alarm);
            CHECK(sim.core->view().next_alarm->when.tm_year == 126);
            sim.set_time("2026-12-28 06:50:00");
            if (restart) sim.restart();
            CHECK_FALSE(sim.core->may_restart(true));
            for (int day = 28; day <= 31; ++day) {
                const auto next = sim.core->view().next_alarm;
                REQUIRE(next);
                CHECK(next->when.tm_year == 126);
                CHECK(next->when.tm_mday == day);
                sim.set_time("2026-12-" + std::to_string(day) + " 07:00:00");
                REQUIRE(sim.motor.running);
                sim.core->stop();
            }
        }
    }
}

TEST_CASE("a weekday alarm remembers at most three days ahead, even across a restart") {
    Simulation sim;
    sim.add(Simulation::on_weekdays(7, 0, kMonday));
    sim.set_time("2027-01-04 07:00:00");
    REQUIRE(sim.motor.running);
    sim.core->stop();
    SUBCASE("exactly three days still protects against a repeat") {
        sim.set_time("2027-01-01 07:00:00");
        sim.restart();
        sim.set_time("2027-01-04 07:00:00");
        CHECK_FALSE(sim.motor.running);
    }
    SUBCASE("a discarded occurrence stays forgotten as the date approaches") {
        sim.set_time("2027-01-01 06:59:59");
        sim.restart();  // now less than three days away
        sim.set_time("2027-01-04 07:00:00");
        CHECK(sim.motor.running);
    }
    SUBCASE("the first correct time after power returns is already in the catch-up window") {
        sim.cut_power();
        sim.set_time("2026-12-28 07:03:00");
        CHECK(sim.motor.running);
    }
}

TEST_CASE("editing a once alarm before time sync keeps its original date") {
    Simulation sim;
    const int id = sim.add(Simulation::at(7, 0));
    sim.cut_power();
    auto alarm = sim.alarm(id);
    alarm.name = "起床";
    sim.add(alarm);
    CHECK(sim.alarm(id).date == Date{2026, 12, 28});
    sim.set_time("2026-12-28 07:02:00");
    CHECK(sim.core->view().active_alarm == "起床");
}

TEST_CASE("a change of the clock moves neither the rings of an active alarm nor its snooze") {
    Simulation sim;
    sim.add(Simulation::at(7, 0));
    sim.run_until("07:00:10");
    SUBCASE("rings") {
        sim.move_time(600);
        sim.run(300);
        CHECK(sim.rings() ==
              Rings{{"07:00:00", 30}, {"07:11:00", 30}, {"07:12:00", 30}, {"07:13:00", 30}, {"07:14:00", 30}});
    }
    SUBCASE("snooze") {
        sim.press();
        sim.move_time(-600);
        sim.run(299);
        CHECK(sim.rings().size() == 1);
        sim.run(32);
        CHECK(sim.rings().size() == 1);
    }
    SUBCASE("snooze, followed by a restart") {
        sim.press();
        sim.move_time(-3600);
        sim.run(2);
        sim.restart(0);
        sim.run(296);
        CHECK(sim.rings().size() == 1);
        sim.run(33);
        CHECK(sim.rings().size() == 1);
    }
}

TEST_CASE("an active alarm carries on after a restart") {
    Simulation sim;
    sim.add(Simulation::at(7, 0));
    sim.run_until("07:01:10");  // in its second ring, which counts as done
    SUBCASE("that keeps the time") {
        sim.restart(5);
        CHECK(sim.core->view().active_alarm);
    }
    SUBCASE("with a short power cut") {
        sim.cut_power();
        sim.run(10);
        CHECK_FALSE(sim.motor.running);
        sim.set_time("2026-12-28 07:01:20");
    }
    sim.run_until("08:00:00");
    CHECK(sim.rings() ==
          Rings{{"07:00:00", 30}, {"07:01:00", 10}, {"07:02:00", 30}, {"07:03:00", 30}, {"07:04:00", 30}});
}

TEST_CASE("a snooze carries on after a restart, and the snoozes used before count") {
    Simulation sim;
    Alarm alarm = Simulation::at(7, 0);
    alarm.name = "起床";
    alarm.rings = 2;
    alarm.snoozes = 1;
    sim.add(alarm);
    sim.run_until("07:00:10");
    sim.press();
    sim.run_until("07:02:00");
    sim.rings();
    SUBCASE("that keeps the time") { sim.restart(5); }
    SUBCASE("with a short power cut") {
        sim.cut_power();
        sim.run(30);
        sim.set_time("2026-12-28 07:02:40");
        sim.run(1);
    }
    CHECK(sim.core->view().active_alarm == "起床");
    CHECK(sim.core->view().snooze_until->tm_min == 5);
    sim.run_until("07:05:09");
    CHECK(sim.rings().empty());
    sim.run_until("07:06:20");  // in the second ring
    CHECK(sim.rings().size() == 1);
    CHECK(sim.motor.running);
    sim.press();
    CHECK_FALSE(sim.core->view().active_alarm);
}

TEST_CASE("a ring that was due in the last 5 minutes is made up for") {
    Simulation sim;
    Alarm alarm = Simulation::at(7, 0);
    alarm.rings = 2;
    alarm.pause_seconds = 60;
    const int id = sim.add(alarm);

    SUBCASE("if it was the first one") {
        sim.run_until("06:59:00");
        sim.cut_power();
        sim.set_time("2026-12-28 07:05:00");
        sim.run_until("08:00:00");
        CHECK(sim.rings() == Rings{{"07:05:00", 30}, {"07:06:30", 30}});
        CHECK_FALSE(sim.alarm(id).enabled);
    }
    SUBCASE("if it was a later one") {
        sim.run_until("07:00:10");
        sim.cut_power();
        sim.set_time("2026-12-28 07:06:30");
        sim.run_until("08:00:00");
        CHECK(sim.rings() == Rings{{"07:00:00", 10}, {"07:06:30", 30}});
    }
    SUBCASE("if it was the first one after a snooze") {
        sim.run_until("07:00:10");
        sim.press();
        sim.cut_power();
        sim.set_time("2026-12-28 07:08:00");
        sim.run_until("08:00:00");
        CHECK(sim.rings() == Rings{{"07:00:00", 10}, {"07:08:00", 30}, {"07:09:30", 30}});
    }
}

TEST_CASE("a ring that was due more than 5 minutes ago is not made up for") {
    Simulation sim;
    Alarm alarm = Simulation::at(7, 0);
    alarm.rings = 2;
    alarm.pause_seconds = 60;
    const int id = sim.add(alarm);

    SUBCASE("if it was the first one") {
        sim.run_until("06:59:00");
        sim.cut_power();
        sim.set_time("2026-12-28 07:05:01");
    }
    SUBCASE("if it was a later one") {
        sim.run_until("07:00:10");
        sim.cut_power();
        sim.set_time("2026-12-28 07:06:31");
    }
    sim.rings();
    sim.run_until("2026-12-29 08:00:00");
    CHECK(sim.rings().empty());
    CHECK_FALSE(sim.core->view().active_alarm);
    CHECK_FALSE(sim.alarm(id).enabled);
    CHECK(sim.storage.values.count("active_alarm") == 0);
}

TEST_CASE("an invalid interrupted alarm cannot ring or hold up the next startup") {
    Simulation sim;
    sim.add(Simulation::on_weekdays(6, 1));
    sim.run(60);
    REQUIRE(sim.motor.running);
    auto &record = sim.storage.values.at("active_alarm");
    SUBCASE("negative ring counter") { record += "rings_done=-2147483648\n"; }
    SUBCASE("impossible snooze") { record += "snoozes_used=11\n"; }
    SUBCASE("narrowing would give a valid hour") { record += "hour=4294967302\n"; }
    SUBCASE("timestamp outside the calendar") { record += "round_start=9223372036854775807\n"; }
    SUBCASE("power cut between deleting an alarm and clearing its active state") {
        sim.storage.values.erase("alarm1");
    }
    sim.restart();
    CHECK_FALSE(sim.core->view().active_alarm);
    CHECK_FALSE(sim.storage.values.contains("active_alarm"));
    sim.run(70);
    CHECK_FALSE(sim.motor.running);
}

TEST_CASE("a damaged schedule cannot ring with defaults or affect another alarm") {
    for (const auto *field : {"enabled=2", "schedule=unknown", "weekdays=4294967298", "date=2026-02-29",
                              "paused_until=bad", "snooze=-1", "rings=oops"}) {
        CAPTURE(field);
        Simulation sim;
        sim.add(Simulation::on_weekdays(6, 1));
        sim.add(Simulation::at(6, 2));
        sim.storage.values.at("alarm1") += std::string(field) + "\n";
        sim.storage.values.at("alarm2") += "future_option=1\n";
        sim.restart();
        REQUIRE(sim.core->alarms().size() == 1);
        sim.run_until("06:01:00");
        CHECK_FALSE(sim.motor.running);
        sim.run_until("06:02:00");
        CHECK(sim.motor.running);
    }
}

TEST_CASE("a damaged timestamp cannot move the next weekday alarm out of the calendar") {
    Simulation sim;
    sim.add(Simulation::on_weekdays(6, 1));
    sim.storage.values.at("alarm1") += "settled=9223372036854775807\n";
    sim.restart();
    REQUIRE(sim.core->view().next_alarm);
    sim.run(60);
    CHECK(sim.motor.running);
}

TEST_CASE("a clock that crashes while ringing does not repeat the ring forever") {
    Simulation sim;
    Alarm alarm = Simulation::at(7, 0);
    alarm.rings = 3;
    sim.add(alarm);
    sim.run_until("07:00:00");
    int rings = 0;
    for (int crash = 0; crash < 20; ++crash) {
        while (!sim.motor.running && sim.time() < "2026-12-28 07:20:00") sim.run(0.02);
        if (!sim.motor.running) break;
        ++rings;
        sim.restart(3);  // right after the motor has started
        CHECK_FALSE(sim.motor.running);
    }
    CHECK(rings == 3);
    CHECK_FALSE(sim.core->view().active_alarm);
}

TEST_CASE("a weekday alarm that crashes the clock at its first ring does not start again") {
    Simulation sim;
    Alarm alarm = Simulation::on_weekdays(7, 0);
    alarm.rings = 1;
    sim.add(alarm);
    sim.run_until("07:00:00");
    REQUIRE(sim.motor.running);
    sim.restart(3);
    sim.rings();
    sim.run_until("08:00:00");
    CHECK(sim.rings().empty());
    sim.run_until("2026-12-29 07:01:00");
    CHECK(sim.rings().size() == 1);
}

TEST_CASE("an alarm that was due while the slide switch was off does not go off later") {
    Simulation sim;
    const int once = sim.add(Simulation::at(7, 0));
    const int daily = sim.add(Simulation::on_weekdays(7, 0));
    sim.turn_switch(false);
    sim.run_until("07:01:00");
    CHECK_FALSE(sim.core->view().active_alarm);
    CHECK_FALSE(sim.alarm(once).enabled);
    CHECK(sim.alarm(daily).enabled);
    SUBCASE("directly") {}
    SUBCASE("after a restart") { sim.restart(); }
    sim.turn_switch(true);
    sim.run_until("08:00:00");
    CHECK(sim.rings().empty());
}

TEST_CASE("an alarm that was active when the switch went off during a power cut has ended") {
    Simulation sim;
    sim.add(Simulation::at(7, 0));
    sim.run_until("07:00:10");
    sim.cut_power();
    sim.turn_switch(false);
    sim.turn_switch(true);
    sim.set_time("2026-12-28 07:00:50");
    sim.rings();
    sim.run_until("08:00:00");
    CHECK(sim.rings().empty());
}

TEST_CASE("an alarm that is set shortly after its time does not go off at once") {
    Simulation sim("2026-12-28 07:02:00");
    sim.add(Simulation::on_weekdays(7, 0));
    sim.run_until("08:00:00");
    CHECK(sim.rings().empty());
}

TEST_CASE("a change in the second when the alarm is due does not swallow it") {
    Simulation sim;
    const int id = sim.add(Simulation::on_weekdays(7, 0));
    sim.run_until("06:59:59");
    sim.clock.advance(1000);  // due, but the core has not had its turn yet
    Alarm alarm = sim.alarm(id);
    alarm.name = "x";
    sim.add(alarm);
    CHECK(sim.motor.running);
}

TEST_CASE("a ring command during an active alarm neither ends it nor moves its next ring") {
    Simulation sim;
    sim.add(Simulation::at(7, 0));
    SUBCASE("while it rests") {
        sim.run_until("07:00:40");
        sim.core->ring_command("5");
        sim.run_until("08:00:00");
        Rings expected = default_rings("07:00");
        expected.insert(expected.begin() + 1, {"07:00:40", 5});
        CHECK(sim.rings() == expected);
    }
    SUBCASE("while it rings, which it cuts short") {
        sim.run_until("07:00:10");
        sim.core->ring_command("5");
        sim.run_until("07:01:31");
        CHECK(sim.rings() == Rings{{"07:00:00", 10}, {"07:00:10", 5}, {"07:01:00", 30}});
    }
    SUBCASE("during a snooze") {
        sim.run_until("07:00:10");
        sim.press();
        sim.run_until("07:01:00");
        sim.core->ring_command("20");
        sim.run_until("07:01:10");
        CHECK(sim.motor.running);
        sim.press();  // stops the bell, and the snooze goes on
        CHECK_FALSE(sim.motor.running);
        sim.run_until("07:05:41");
        CHECK(sim.rings() == Rings{{"07:00:00", 10}, {"07:01:00", 10}, {"07:05:10", 30}});
    }
    SUBCASE("that lasts into its next ring") {
        sim.run_until("07:00:50");
        sim.core->ring_command("30");
        sim.run_until("07:02:00");
        CHECK(sim.rings() == Rings{{"07:00:00", 30}, {"07:00:50", 10}, {"07:01:00", 30}});
    }
}

TEST_CASE("no alarm rings while the time is unknown") {
    Simulation sim;
    sim.add(Simulation::on_weekdays(7, 0));
    sim.cut_power();
    CHECK_FALSE(sim.core->view().now);
    CHECK_FALSE(sim.core->view().next_alarm);
    sim.run(26 * 3600);
    CHECK(sim.rings().empty());
}

TEST_CASE("an update restarts the clock neither during a ring or an alarm nor shortly before one") {
    Simulation sim;
    const auto may_restart = [&] {
        CHECK(sim.core->may_restart(true) == sim.core->may_restart(false));
        return sim.core->may_restart(false);
    };
    CHECK(may_restart());

    sim.add(Simulation::at(7, 0));
    sim.run_until("06:49:59");
    CHECK(may_restart());
    sim.run_until("06:50:00");  // 10 minutes before
    CHECK_FALSE(may_restart());
    sim.run_until("06:59:59");
    CHECK_FALSE(may_restart());
    sim.clock.advance(1000);  // due, but the core has not had its turn yet
    CHECK_FALSE(may_restart());
    sim.run_until("07:00:45");  // it rests
    CHECK_FALSE(may_restart());
    sim.press();
    sim.run_until("07:03:00");  // it snoozes
    CHECK_FALSE(may_restart());
    sim.hold(3.5);
    CHECK(may_restart());

    sim.core->ring_command("5");
    CHECK_FALSE(may_restart());
    sim.run(5.1);
    CHECK(may_restart());
}

TEST_CASE("an automatic update also waits until setup mode is over") {
    Simulation sim;
    sim.core->start_setup_mode();
    CHECK_FALSE(sim.core->may_restart(true));
    CHECK(sim.core->may_restart(false));
    sim.press();
    CHECK(sim.core->may_restart(true));
}

TEST_SUITE_END();

}  // namespace netbell
