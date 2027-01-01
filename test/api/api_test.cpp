#include "api.h"

#include <string>

#include "../core/simulation.h"

namespace netbell {
namespace {

const std::string kDone = R"({"ok":true})";

std::string refused(const std::string &reason) { return R"({"ok":false,"error":")" + reason + R"("})"; }

struct Client : Simulation {
    std::string ask(const std::string &request) { return answer(*core, request); }
    std::string put(const std::string &alarm) { return ask(R"({"op":"put_alarm","alarm":)" + alarm + "}"); }
    std::string set(const std::string &settings) {
        return ask(R"({"op":"set_settings","settings":)" + settings + "}");
    }
};

TEST_CASE_FIXTURE(Client, "an alarm needs only a time, and everything can be read back") {
    CHECK(put(R"({"hour":7,"minute":5})") == R"({"id":1,"ok":true})");
    CHECK(ask(R"({"op":"get_alarms"})") ==
          R"({"alarms":[{"id":1,"enabled":true,"name":"","schedule":"once","date":"2026-12-28","weekdays":[],)"
          R"("paused_until":null,"snooze":true,"hour":7,"minute":5,"ring_seconds":30,"pause_seconds":30,)"
          R"("rings":5,"snooze_minutes":5,"snoozes":3}],"alarm_revision":1,"ok":true})");
}

TEST_CASE_FIXTURE(Client, "an alarm can be given in full") {
    CHECK(put(R"({"enabled":false,"name":"起床","schedule":"weekdays","weekdays":[1,2,6],)"
              R"("paused_until":"2027-01-04","snooze":false,"hour":23,"minute":59,"ring_seconds":1,)"
              R"("pause_seconds":5,"rings":20,"snooze_minutes":30,"snoozes":10})") == R"({"id":1,"ok":true})");
    Alarm expected = Simulation::on_weekdays(23, 59, 0b1000110);
    expected.id = 1;
    expected.enabled = false;
    expected.name = "起床";
    expected.paused_until = Date{2027, 1, 4};
    expected.snooze = false;
    expected.ring_seconds = 1;
    expected.pause_seconds = 5;
    expected.rings = 20;
    expected.snooze_minutes = 30;
    expected.snoozes = 10;
    CHECK(alarm(1) == expected);
}

TEST_CASE_FIXTURE(Client, "a change keeps every field that it does not name") {
    put(R"({"hour":7,"minute":5,"name":"起床","schedule":"weekdays","weekdays":[1],"paused_until":"2027-01-04"})");
    CHECK(put(R"({"id":1,"minute":30})") == R"({"id":1,"ok":true})");
    CHECK(alarm(1).hour == 7);
    CHECK(alarm(1).minute == 30);
    CHECK(alarm(1).name == "起床");
    CHECK(alarm(1).paused_until == Date{2027, 1, 4});
    CHECK(put(R"({"id":1,"paused_until":null})") == R"({"id":1,"ok":true})");
    CHECK(!alarm(1).paused_until);
}

TEST_CASE_FIXTURE(Client, "a partial edit as an alarm falls due does not enable it again") {
    REQUIRE(put(R"({"hour":6,"minute":1})") == R"({"id":1,"ok":true})");
    clock.advance(60000);  // the request arrives before the next tick
    CHECK(put(R"({"id":1,"name":"出発"})") == R"({"id":1,"ok":true})");
    CHECK(motor.running);
    CHECK(alarm(1).name == "出発");
    CHECK_FALSE(alarm(1).enabled);
    CHECK_FALSE(core->view().next_alarm);
    restart();
    CHECK_FALSE(alarm(1).enabled);
}

TEST_CASE_FIXTURE(Client, "an alarm with a wrong field is refused, and nothing changes") {
    put(R"({"hour":7,"minute":5})");
    const Alarm before = alarm(1);
    CHECK(put(R"({"hour":7})") == refused("minute"));
    CHECK(put(R"({"id":1,"hour":24})") == refused("hour"));
    CHECK(put(R"({"id":1,"hour":7.5})") == refused("hour"));
    CHECK(put(R"({"id":1,"hour":"7"})") == refused("hour"));
    CHECK(put(R"({"id":1,"enabled":1})") == refused("enabled"));
    CHECK(put(R"({"id":1,"name":7})") == refused("name"));
    CHECK(put(R"({"id":1,"schedule":"never"})") == refused("schedule"));
    CHECK(put(R"({"id":1,"date":"2026-02-30"})") == refused("date"));
    CHECK(put(R"({"id":1,"weekdays":[7]})") == refused("weekdays"));
    CHECK(put(R"({"id":1,"weekdays":1})") == refused("weekdays"));
    CHECK(put(R"({"id":1,"colour":1})") == refused("colour"));
    CHECK(put(R"({"id":2,"hour":8})") == refused("id"));
    CHECK(put(R"({"id":0,"hour":8,"minute":5})") == refused("id"));
    CHECK(put(R"({"id":"1","hour":8})") == refused("id"));
    CHECK(put("7") == refused("alarm"));
    CHECK(ask(R"({"op":"put_alarm"})") == refused("alarm"));
    CHECK(alarm(1) == before);
}

TEST_CASE_FIXTURE(Client, "alarms can be deleted") {
    put(R"({"hour":7,"minute":5})");
    CHECK(ask(R"({"op":"delete_alarm","id":2})") == refused("id"));
    CHECK(ask(R"({"op":"delete_alarm"})") == refused("id"));
    CHECK(ask(R"({"op":"delete_alarm","id":1})") == kDone);
    CHECK(ask(R"({"op":"get_alarms"})") == R"({"alarms":[],"alarm_revision":2,"ok":true})");
}

TEST_CASE_FIXTURE(Client, "the status tells clients when they need a new alarm list") {
    cut_power();
    const auto first = core->alarm_revision();
    const auto check_revision = [&](int changes) {
        const std::string field = R"("alarm_revision":)" + std::to_string(first + changes) + ",";
        CHECK(ask(R"({"op":"get_status"})").contains(field));
        CHECK(ask(R"({"op":"get_alarms"})").contains(field));
    };
    check_revision(0);
    add(Simulation::at(6, 1));
    check_revision(1);
    set_time("2026-12-28 06:00:00");  // fills in the date
    check_revision(2);
    put(R"({"hour":8,"minute":30,"enabled":false})");
    put(R"({"id":2,"name":"later"})");
    check_revision(4);
    put(R"({"id":2,"name":"later"})");
    storage.works = false;
    CHECK(put(R"({"id":2,"minute":45})") == refused("storage"));
    CHECK(ask(R"({"op":"delete_alarm","id":2})") == refused("storage"));
    storage.works = true;
    check_revision(4);
    run(60);  // a one-time alarm turns itself off
    check_revision(5);
    CHECK(ask(R"({"op":"delete_alarm","id":2})") == kDone);
    check_revision(6);
}

TEST_CASE_FIXTURE(Client, "an old list cannot change a replacement alarm using the same ID") {
    REQUIRE(add(Simulation::at(7, 0)) == 1);
    const auto edit = R"({"op":"put_alarm","alarm_revision":1,"alarm":{"id":1,"name":"早起き"}})";
    const auto erase = R"({"op":"delete_alarm","alarm_revision":1,"id":1})";
    REQUIRE(add(Simulation::at(8, 0)) == 2);
    put(R"({"id":1,"enabled":false})");
    CHECK(ask(edit) == R"({"id":1,"ok":true})");  // same alarm, other changes are fine
    CHECK_FALSE(alarm(1).enabled);
    CHECK(ask(erase) == kDone);

    REQUIRE(add(Simulation::at(9, 0)) == 1);
    const auto replacement = alarm(1);
    CHECK(ask(edit) == refused("alarm_revision"));
    CHECK(ask(erase) == refused("alarm_revision"));
    CHECK(alarm(1) == replacement);
    CHECK(core->alarm_revision() == 6);
    CHECK(ask(R"({"op":"delete_alarm","alarm_revision":6,"id":1})") == kDone);
}

TEST_CASE_FIXTURE(Client, "an editor open across a restart cannot change a replacement alarm") {
    REQUIRE(add(Simulation::at(7, 0)) == 1);
    const auto old = std::to_string(core->alarm_revision());
    REQUIRE(ask(R"({"op":"delete_alarm","id":1})") == kDone);
    REQUIRE(add(Simulation::at(8, 0)) == 1);
    restart();
    const auto first = core->alarm_revision();
    REQUIRE(first > 0xffffffffULL);
    put(R"({"id":1,"name":"saved"})");
    REQUIRE(core->alarm_revision() == first + 1);  // the old list was also one change after boot
    const auto replacement = alarm(1);
    CHECK(ask(R"({"op":"put_alarm","alarm":{"id":1,"hour":9},"alarm_revision":)" + old + "}") ==
          refused("alarm_revision"));
    CHECK(ask(R"({"op":"delete_alarm","id":1,"alarm_revision":)" + old + "}") == refused("alarm_revision"));
    CHECK(alarm(1) == replacement);

    // A list read after boot can still address an alarm loaded from storage, even after a field edit.
    CHECK(ask(R"({"op":"delete_alarm","id":1,"alarm_revision":)" + std::to_string(first) + "}") == kDone);
}

TEST_CASE_FIXTURE(Client, "the list number must be a valid integer from this boot") {
    add(Simulation::at(7, 0));
    for (const std::string value : {"null", "false", "-1", "0.5", "2", "4294967296", "1e100", R"("0")"}) {
        CAPTURE(value);
        CHECK(ask(R"({"op":"delete_alarm","id":1,"alarm_revision":)" + value + "}") ==
              refused("alarm_revision"));
    }
    CHECK(ask(R"({"op":"delete_alarm","id":1,"alarm_revision":1})") == kDone);
}

TEST_CASE_FIXTURE(Client, "a failed deletion leaves the alarm running and can be retried") {
    add(Simulation::on_weekdays(6, 1));
    run(60);
    REQUIRE(motor.running);
    storage.works = false;
    const auto request = R"({"op":"delete_alarm","id":1})";
    CHECK(ask(request) == refused("storage"));
    CHECK(motor.running);
    CHECK(core->alarms().size() == 1);
    storage.works = true;
    CHECK(ask(request) == kDone);
    CHECK_FALSE(motor.running);
    restart();
    CHECK(core->alarms().empty());
    CHECK_FALSE(core->view().active_alarm);
}

TEST_CASE_FIXTURE(Client, "settings can be read and changed, but passwords cannot be read") {
    CHECK(set(R"({"identifier":"bed-1","mqtt_host":"broker.example","mqtt_password":"secret 1","volume":70})") ==
          kDone);
    CHECK(set(R"({"lan_password":"secret 2","mqtt_port":1234})") == kDone);
    CHECK(core->settings().mqtt_password == "secret 1");
    CHECK(core->settings().lan_password == "secret 2");

    const std::string settings = ask(R"({"op":"get_settings"})");
    CHECK(settings == R"({"settings":{"identifier":"bed-1","time_zone":"JST-9",)"
                      R"("mqtt_host":"broker.example","mqtt_user":"","update_url":"","volume":70,)"
                      R"("bell_strength":20,"brightness":100,"mqtt_port":1234},"ok":true})");
    for (const char *request : {"get_status", "get_settings", "get_alarms"}) {
        CHECK_FALSE(ask(R"({"op":")" + std::string(request) + R"("})").contains("secret"));
    }
}

TEST_CASE_FIXTURE(Client, "a wrong setting is refused with its name, and nothing changes") {
    const Settings before = core->settings();
    CHECK(set(R"({"volume":50,"identifier":"Bed"})") == refused("identifier"));
    CHECK(set(R"({"volume":101})") == refused("volume"));
    CHECK(set(R"({"volume":"50"})") == refused("volume"));
    CHECK(set(R"({"update_url":"http://example.org/netbell.bin"})") == refused("update_url"));
    CHECK(set(R"({"wifi":"x"})") == refused("wifi"));
    CHECK(ask(R"({"op":"set_settings"})") == refused("settings"));
    CHECK(core->settings() == before);
}

TEST_CASE_FIXTURE(Client, "the bell can be rung and stopped") {
    CHECK(ask(R"({"op":"ring","seconds":10})") == kDone);
    CHECK(motor.running);
    CHECK(ask(R"({"op":"stop"})") == kDone);
    CHECK(!motor.running);
    CHECK(ask(R"({"op":"ring","seconds":-1})") == refused("seconds"));
    CHECK(ask(R"({"op":"ring"})") == refused("seconds"));
    CHECK(!motor.running);
}

TEST_CASE_FIXTURE(Client, "the uploaded sound can be played and stopped") {
    CHECK(ask(R"({"op":"play_sound"})") == refused("sound"));
    core->report(FileStatus{"face", 1, true});
    CHECK(ask(R"({"op":"play_sound"})") == kDone);
    CHECK(speaker.file_plays);
    CHECK(ask(R"({"op":"stop_sound"})") == kDone);
    CHECK(!speaker.file_plays);
}

TEST_CASE_FIXTURE(Client, "the default face can be brought back") {
    CHECK(ask(R"({"op":"reset_face"})") == kDone);
    files.busy = true;
    CHECK(ask(R"({"op":"reset_face"})") == refused("busy"));
    CHECK(files.resets == 1);
}

TEST_CASE_FIXTURE(Client, "only an available snooze can be started by a command") {
    const auto snooze = [&] { return ask(R"({"op":"snooze"})"); };
    const auto status = [&] { return ask(R"({"op":"get_status"})"); };
    CHECK(snooze() == refused("no_snooze"));
    core->ring(10);
    CHECK(snooze() == refused("no_snooze"));
    CHECK(motor.running);
    put(R"({"hour":6,"minute":1,"snooze_minutes":2,"snoozes":1})");
    run(65);
    REQUIRE(motor.running);
    CHECK(status().contains(R"("snooze_minutes":2)"));
    CHECK(snooze() == kDone);
    CHECK_FALSE(motor.running);
    CHECK(status().contains(R"("snooze_until":"2026-12-28T06:03:05","snooze_minutes":null)"));
    run(10);
    CHECK(snooze() == refused("no_snooze"));
    restart();
    run_until("06:03:05");
    REQUIRE(motor.running);
    CHECK(snooze() == refused("no_snooze"));
    CHECK(motor.running);
    CHECK(core->view().active_alarm);
    CHECK_FALSE(core->view().snooze_minutes);
}

TEST_CASE_FIXTURE(Client, "a snooze command works between rings and respects the alarm's setting") {
    Alarm wake = Simulation::at(6, 1);
    SUBCASE("enabled") {
        add(wake);
        run(100);
        REQUIRE_FALSE(motor.running);
        CHECK(ask(R"({"op":"snooze"})") == kDone);
        CHECK(core->view().snooze_until);
    }
    SUBCASE("disabled") {
        wake.snooze = false;
        add(wake);
        run(65);
        CHECK(ask(R"({"op":"snooze"})") == refused("no_snooze"));
        CHECK(motor.running);
    }
}

TEST_CASE_FIXTURE(Client, "the status shows what the clock is doing") {
    put(R"({"hour":7,"minute":0,"name":"起床","schedule":"weekdays","weekdays":[1]})");
    core->report(WifiStatus{true, "192.0.2.7", -61});
    core->report(MqttStatus::Connected);
    core->report(FileStatus{"海", 1, true});
    run_until("07:00:10");
    press();
    CHECK(ask(R"({"op":"get_status"})") ==
          R"({"status":{"time":"2026-12-28T07:00:10","next_alarm":{"time":"2027-01-04T07:00:00","name":"起床"},)"
          R"("active_alarm":"起床","snooze_until":"2026-12-28T07:05:10","snooze_minutes":null,"alarm_revision":1,)"
          R"("ringing":false,"switch":true,"wifi":true,)"
          R"("address":"192.0.2.7","signal":-61,"mqtt":"connected","face":"海","sound":true,)"
          R"("playing_sound":false,"setup_mode":false,"update_progress":null,"version":"1.0",)"
          R"("last_update":"",)"
          R"("uptime":3610,"restart_reason":"power on"},"ok":true})");
    cut_power();
    CHECK(ask(R"({"op":"get_status"})").contains(R"("time":null,"next_alarm":null,"active_alarm":null)"));
}

TEST_CASE_FIXTURE(Client, "live status distinguishes idle, setup tones, playback and update progress") {
    const auto status = [&] { return ask(R"({"op":"get_status"})"); };
    core->start_setup_mode();
    core->report(FileStatus{"default", 1, true});
    core->report(UpdateStatus{0, ""});
    CHECK(status().contains(R"("playing_sound":false,"setup_mode":true,"update_progress":0)"));
    REQUIRE(core->play_sound());
    core->report(UpdateStatus{45, ""});
    CHECK(status().contains(R"("playing_sound":true,"setup_mode":true,"update_progress":45)"));
    core->ring(1);
    CHECK(status().contains(R"("playing_sound":false)"));
}

TEST_CASE_FIXTURE(Client, "only a single unambiguous request can change the clock") {
    const std::string ring = R"({"op":"ring","seconds":5})";
    CHECK(ask(ring + "{}") == refused("json"));
    CHECK(ask(ring + '\0') == refused("json"));
    CHECK(ask(ring + std::string(8193 - ring.size(), ' ')) == refused("json"));
    CHECK(ask(R"({"op":"ring\u0000x","seconds":5})") == refused("json"));
    CHECK(ask(R"({"op":"ring","op":"stop","seconds":5})") == refused("json"));
    CHECK_FALSE(motor.running);
    CHECK(set(R"({"lan_password":"new\u0000secret"})") == refused("json"));
    CHECK(set(R"({"lan_password":"new\uZZZZsecret"})") == refused("json"));
    CHECK(core->settings().lan_password == "random");
    add(Simulation::at(7, 0));
    CHECK(put(R"({"id":1,"\u0069d":0})") == refused("json"));
    CHECK(core->alarms().size() == 1);
    CHECK(set(R"({"lan_password":"\\u0000"})") == kDone);
    CHECK(core->settings().lan_password == R"(\u0000)");
    CHECK(ask("\t" + ring + std::string(8190 - ring.size(), ' ') + "\n") == kDone);
    CHECK(motor.running);
}

TEST_CASE_FIXTURE(Client, "anything that is not a request is refused") {
    CHECK(ask("") == refused("json"));
    CHECK(ask("{") == refused("json"));
    CHECK(ask("[]") == refused("json"));
    CHECK(ask("7") == refused("json"));
    CHECK(ask("{}") == refused("op"));
    CHECK(ask(R"({"op":7})") == refused("op"));
    CHECK(ask(R"({"op":"explode"})") == refused("op"));
    CHECK(ask(std::string(100'000, '[')) == refused("json"));
    CHECK(put(R"({"hour":7,"minute":5,"name":"[[[[[{{{{{\"]"})") == R"({"id":1,"ok":true})");
}

}  // namespace
}  // namespace netbell
