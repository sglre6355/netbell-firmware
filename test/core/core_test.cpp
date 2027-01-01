// The bell, the button, setup mode and the settings: docs/requirements.md

#include "simulation.h"

namespace netbell {

TEST_SUITE_BEGIN("bell");

TEST_CASE("a ring command is a whole number of seconds or stop, anything else is ignored") {
    Simulation sim;
    const auto rings_after = [&](const std::string &command) {
        sim.core->ring_command(command);
        sim.run(40);
        return sim.rings();
    };
    CHECK(rings_after("10") == Rings{{"06:00:00", 10}});
    for (const char *command : {"", "stop", "ring", "10s", " 10", "10 ", "+10", "-10", "1.5", "1e1", "0x10", "STOP",
                                "1\n", "\xEF\xBC\x91"}) {
        CAPTURE(std::string(command));
        CHECK(rings_after(command).empty());
    }
}

TEST_CASE("anything that is not a command leaves a ring as it is") {
    Simulation sim;
    sim.core->ring_command("10");
    sim.run(5);
    for (const char *command : {"", "stop ", "stopp", "-1", "x"}) sim.core->ring_command(command);
    sim.run(10);
    CHECK(sim.rings() == Rings{{"06:00:00", 10}});
}

TEST_CASE("a ring lasts 30 seconds at most, whatever started it") {
    Simulation sim;
    const auto length = [&] {
        sim.run(100);
        const Rings rings = sim.rings();
        REQUIRE(rings.size() == 1);
        return rings[0].seconds;
    };
    for (const char *command : {"30", "31", "3600", "99999999999999999999999999"}) {
        CAPTURE(std::string(command));
        sim.core->ring_command(command);
        CHECK(length() == 30);
    }
    sim.core->ring(31);
    CHECK(length() == 30);
    sim.core->ring(INT64_MAX);
    CHECK(length() == 30);
}

TEST_CASE("a new command during a ring replaces the time that is left") {
    Simulation sim;
    sim.core->ring_command("20");
    sim.run(5);
    SUBCASE("with more") {
        sim.core->ring_command("30");
        sim.run(60);
        CHECK(sim.rings() == Rings{{"06:00:00", 5}, {"06:00:05", 30}});
    }
    SUBCASE("with less") {
        sim.core->ring_command("2");
        sim.run(60);
        CHECK(sim.rings() == Rings{{"06:00:00", 5}, {"06:00:05", 2}});
    }
    SUBCASE("with nothing") {
        sim.core->ring_command("0");
        CHECK_FALSE(sim.motor.running);
    }
}

TEST_CASE("the button, stop and the slide switch end a ring") {
    Simulation sim;
    sim.core->ring(30);
    sim.run(5);
    SUBCASE("button") { sim.press(); }
    SUBCASE("stop") { sim.core->ring_command("stop"); }
    SUBCASE("switch") { sim.turn_switch(false); }
    CHECK_FALSE(sim.motor.running);
    sim.run(30);
    CHECK(sim.rings().size() == 1);
    CHECK_FALSE(sim.core->view().setup_mode);
}

TEST_CASE("nothing rings while the slide switch is off") {
    Simulation sim;
    sim.turn_switch(false);
    CHECK_FALSE(sim.core->view().switch_on);
    sim.core->ring_command("10");
    sim.core->ring(10);
    sim.run(1);
    sim.turn_switch(true);
    sim.run(20);
    CHECK(sim.rings().empty());
    CHECK(sim.core->view().switch_on);
}

TEST_CASE("a restart leaves the motor off") {
    Simulation sim;
    sim.core->ring(30);
    sim.run(1);
    sim.restart();
    CHECK_FALSE(sim.motor.running);
    CHECK_FALSE(sim.core->view().ringing);
}

TEST_CASE("the bell rings with the strength of the settings") {
    Simulation sim;
    Settings settings = sim.core->settings();
    settings.bell_strength = 0;
    REQUIRE(sim.core->change_settings(settings));
    sim.core->ring(1);
    CHECK(sim.motor.running);
    CHECK(sim.motor.strength == 0);
}

TEST_SUITE_END();
TEST_SUITE_BEGIN("button");

TEST_CASE("a press shorter than three readings is not one") {
    Simulation sim;
    sim.core->ring(30);
    sim.button_down = true;
    sim.run(0.04);
    sim.button_down = false;
    sim.run(1);
    CHECK(sim.motor.running);
    sim.button_down = true;
    sim.run(0.06);
    CHECK_FALSE(sim.motor.running);
}

TEST_CASE("3 seconds and letting go starts setup mode, and the display says so") {
    Simulation sim;
    sim.button_down = true;
    sim.run(1);
    CHECK(sim.core->view().hint == Hint::HoldForSetup);
    sim.run(1.9);
    CHECK(sim.core->view().hint == Hint::HoldForSetup);
    CHECK_FALSE(sim.core->view().setup_mode);
    SUBCASE("too early") {
        sim.button_down = false;
        sim.run(1);
        CHECK_FALSE(sim.core->view().setup_mode);
    }
    SUBCASE("long enough") {
        sim.run(0.3);
        CHECK(sim.core->view().hint == Hint::ReleaseForSetup);
        CHECK_FALSE(sim.core->view().setup_mode);
        sim.button_down = false;
        sim.run(0.1);
        CHECK(sim.core->view().setup_mode);
    }
    CHECK(sim.core->view().hint == Hint::None);
    CHECK(sim.system.resets == 0);
}

TEST_CASE("20 seconds ask for a reset, and another press within 10 seconds confirms it") {
    Simulation sim;
    sim.button_down = true;
    sim.run(19.9);
    CHECK(sim.core->view().hint == Hint::ReleaseForSetup);
    sim.run(0.2);
    CHECK(sim.core->view().hint == Hint::ConfirmReset);
    sim.button_down = false;
    sim.run(1);
    CHECK_FALSE(sim.core->view().setup_mode);
    CHECK(sim.core->view().hint == Hint::ConfirmReset);
    CHECK(sim.system.resets == 0);
    SUBCASE("in time") {
        sim.run(8);
        sim.press();
        CHECK(sim.system.resets == 1);
    }
    SUBCASE("too late") {
        sim.run(9.5);
        CHECK(sim.core->view().hint == Hint::None);
        sim.press();
        CHECK(sim.system.resets == 0);
    }
    SUBCASE("never while the bell rings, because the press stops it") {
        sim.core->ring(30);
        sim.press();
        CHECK_FALSE(sim.motor.running);
        CHECK(sim.system.resets == 0);
    }
}

TEST_CASE("a press confirmed on the reset deadline is too late") {
    Simulation sim;
    sim.button_down = true;
    sim.run(20.06);  // debounced at 60 ms
    REQUIRE(sim.core->view().hint == Hint::ConfirmReset);
    sim.button_down = false;
    sim.run(9.94);
    sim.button_down = true;
    sim.run(0.06);
    CHECK(sim.system.resets == 0);
    CHECK(sim.core->view().hint == Hint::HoldForSetup);
}

TEST_CASE("releasing exactly at 20 seconds asks for confirmation instead of starting setup") {
    Simulation sim;
    sim.hold(20);
    CHECK(sim.core->view().hint == Hint::ConfirmReset);
    CHECK_FALSE(sim.core->view().setup_mode);
    CHECK(sim.system.resets == 0);
}

TEST_CASE("holding on after a press that stopped the bell or ended setup mode does nothing") {
    Simulation sim;
    SUBCASE("bell") { sim.core->ring(30); }
    SUBCASE("setup mode") { sim.core->start_setup_mode(); }
    sim.button_down = true;
    for (int i = 0; i < 45; ++i) {
        sim.run(1);
        CHECK(sim.core->view().hint == Hint::None);
    }
    sim.button_down = false;
    sim.run(1);
    CHECK_FALSE(sim.motor.running);
    CHECK_FALSE(sim.core->view().setup_mode);
    CHECK(sim.system.resets == 0);
}

TEST_CASE("a button that is down when the clock starts does nothing until it is let go") {
    Simulation sim;
    sim.button_down = true;
    sim.restart();
    sim.run(40);
    CHECK(sim.core->view().hint == Hint::None);
    sim.button_down = false;
    sim.run(1);
    CHECK_FALSE(sim.core->view().setup_mode);
    sim.hold(11);
    CHECK(sim.core->view().setup_mode);
}

TEST_SUITE_END();
TEST_SUITE_BEGIN("setup mode");

TEST_CASE("setup mode ends after 10 minutes without activity or with a press") {
    Simulation sim;
    sim.core->start_setup_mode();
    sim.run(599);
    CHECK(sim.core->view().setup_mode);
    SUBCASE("without activity") {
        sim.run(2);
        CHECK_FALSE(sim.core->view().setup_mode);
    }
    SUBCASE("activity") {
        SUBCASE("reported by an adapter") { sim.core->report_activity(); }
        SUBCASE("a change of the settings") {
            REQUIRE(sim.core->change_settings(sim.core->settings()));
        }
        SUBCASE("a new alarm") { sim.add(Simulation::at(20, 0)); }
        SUBCASE("starting it again") { sim.core->start_setup_mode(); }
        sim.run(599);
        CHECK(sim.core->view().setup_mode);
        sim.run(2);
        CHECK_FALSE(sim.core->view().setup_mode);
    }
    SUBCASE("press") {
        sim.press();
        CHECK_FALSE(sim.core->view().setup_mode);
    }
}

TEST_CASE("activity does not start setup mode") {
    Simulation sim;
    sim.core->report_activity();
    CHECK_FALSE(sim.core->view().setup_mode);
}

TEST_CASE("alarms and ring commands work as usual in setup mode") {
    Simulation sim;
    Alarm alarm = Simulation::at(6, 5);
    alarm.rings = 1;
    alarm.snooze = false;
    sim.add(alarm);
    sim.core->start_setup_mode();
    sim.core->ring_command("5");
    sim.run_until("06:05:10");
    CHECK(sim.motor.running);
    sim.press();  // stops the bell, and setup mode stays on
    CHECK_FALSE(sim.motor.running);
    CHECK(sim.core->view().setup_mode);
    CHECK(sim.rings() == Rings{{"06:00:00", 5}, {"06:05:00", 10}});
}

TEST_CASE("the speaker plays only in setup mode, and not while the bell rings") {
    Simulation sim;
    sim.core->report_step(true);
    CHECK(sim.speaker.sounds.empty());

    sim.core->start_setup_mode();
    sim.core->start_setup_mode();  // it is on already
    sim.core->report_step(true);
    sim.core->report_step(false);
    CHECK(sim.speaker.sounds == std::vector{Sound::SetupStarted, Sound::Success, Sound::Failure});
    CHECK(sim.speaker.volume == sim.core->settings().volume);

    CHECK(sim.speaker.playing);
    sim.core->ring(5);
    CHECK_FALSE(sim.speaker.playing);
    sim.core->report_step(true);
    CHECK(sim.speaker.sounds.size() == 3);

    sim.press();
    sim.press();
    CHECK_FALSE(sim.core->view().setup_mode);
    sim.core->report_step(false);
    CHECK(sim.speaker.sounds.size() == 3);
}

TEST_SUITE_END();
TEST_SUITE_BEGIN("settings");

const char *change(Simulation &sim, auto member, auto value) {
    Settings settings = sim.core->settings();
    settings.*member = value;
    const auto result = sim.core->change_settings(settings);
    return result ? "" : result.error().reason;
}

TEST_CASE("the defaults") {
    Simulation sim;
    const Settings &settings = sim.core->settings();
    CHECK(settings.identifier == "1a2b");
    CHECK(settings.time_zone == "JST-9");
    CHECK(settings.mqtt_host == "");
    CHECK(settings.update_url == "");
    CHECK(settings.lan_password == "random");
}

TEST_CASE("the random password of the LAN page is made only once") {
    Simulation sim;
    CHECK(sim.storage.values["lan_password"] == "random");
    sim.storage.values["lan_password"] = "first";
    sim.restart();
    CHECK(sim.core->settings().lan_password == "first");
}

TEST_CASE("a damaged stored number cannot wrap to a valid setting") {
    Simulation sim;
    sim.storage.values["volume"] = "4294967396";  // 2^32 + 100
    sim.storage.values["mqtt_port"] = "-4294967295";
    sim.storage.values["bell_strength"] = "75";
    sim.restart();
    const Settings &settings = sim.core->settings();
    CHECK(settings.volume == Settings{}.volume);
    CHECK(settings.mqtt_port == Settings{}.mqtt_port);
    CHECK(settings.bell_strength == 75);
}

TEST_CASE("all settings survive a restart") {
    Simulation sim;
    Settings settings;
    settings.identifier = "bed-room-2";
    settings.time_zone = "CET-1CEST,M3.5.0,M10.5.0/3";
    settings.volume = 0;
    settings.bell_strength = 100;
    settings.brightness = 30;
    settings.mqtt_host = "broker.example.com";
    settings.mqtt_port = 8884;
    settings.mqtt_user = "ユーザー";
    settings.mqtt_password = "p=1 \"2\"";
    settings.update_url = "https://example.com/netbell.bin";
    settings.lan_password = "合言葉";
    REQUIRE(sim.core->change_settings(settings));
    CHECK(sim.core->settings() == settings);
    sim.restart();
    CHECK(sim.core->settings() == settings);
}

TEST_CASE("values that do not fit are refused") {
    Simulation sim;
    const Settings before = sim.core->settings();
    for (const char *text : {"", "Bedroom", "bed room", "bed_room", "寝室", "123456789012345678901"}) {
        CAPTURE(std::string(text));
        CHECK(change(sim, &Settings::identifier, text) == std::string("identifier"));
    }
    for (const char *text : {"", "Asia/Tokyo", "JST", "JST-9 ", "CET-1CEST,M3.5.0", "CET-1CEST,M13.5.0,M10.5.0"}) {
        CAPTURE(std::string(text));
        CHECK(change(sim, &Settings::time_zone, text) == std::string("time_zone"));
    }
    for (const char *text : {"mqtts://example.com", "example.com:8883", "a b", "x/y"}) {
        CAPTURE(std::string(text));
        CHECK(change(sim, &Settings::mqtt_host, text) == std::string("mqtt_host"));
    }
    for (const char *text : {"http://example.com/x", "example.com/x", "https://", "https:///x", "https://a b/x"}) {
        CAPTURE(std::string(text));
        CHECK(change(sim, &Settings::update_url, text) == std::string("update_url"));
    }
    CHECK(change(sim, &Settings::lan_password, "") == std::string("lan_password"));
    CHECK(change(sim, &Settings::mqtt_password, "a\nb") == std::string("mqtt_password"));
    for (const int value : {-1, 101}) {
        CHECK(change(sim, &Settings::volume, value) == std::string("volume"));
        CHECK(change(sim, &Settings::bell_strength, value) == std::string("bell_strength"));
        CHECK(change(sim, &Settings::brightness, value) == std::string("brightness"));
    }
    for (const int value : {0, 65536}) CHECK(change(sim, &Settings::mqtt_port, value) == std::string("mqtt_port"));
    CHECK(sim.core->settings() == before);
}

TEST_CASE("the broker and the update address can be removed again") {
    Simulation sim;
    CHECK(change(sim, &Settings::mqtt_host, "example.com") == std::string());
    CHECK(change(sim, &Settings::update_url, "https://example.com/x") == std::string());
    CHECK(change(sim, &Settings::mqtt_host, "") == std::string());
    CHECK(change(sim, &Settings::update_url, "") == std::string());
}

TEST_CASE("a change of the time zone takes effect at once") {
    Simulation sim;
    sim.add(Simulation::on_weekdays(7, 0));
    CHECK(change(sim, &Settings::time_zone, "CET-1CEST,M3.5.0,M10.5.0/3") == std::string());
    CHECK(sim.core->view().now->tm_hour == 22);
    CHECK(sim.core->view().next_alarm->when.tm_hour == 7);
}

TEST_SUITE_END();
TEST_SUITE_BEGIN("view");

FileStatus with_sound() { return {"face", 1, true}; }

TEST_CASE("the uploaded sound plays on command, also outside setup mode") {
    Simulation sim;
    CHECK(sim.core->play_sound().error().reason == std::string("sound"));
    sim.core->report(with_sound());
    sim.run(1);
    CHECK(sim.core->play_sound());
    CHECK(sim.speaker.file_plays);
    CHECK(sim.speaker.volume == 50);
    sim.core->stop_sound();
    CHECK(!sim.speaker.file_plays);
}

TEST_CASE("a sound command is play or stop, anything else is ignored") {
    Simulation sim;
    sim.core->report(with_sound());
    sim.run(1);
    for (const char *command : {"", "Play", "play ", "1", "10"}) sim.core->sound_command(command);
    CHECK(sim.speaker.files_played == 0);
    sim.core->sound_command("play");
    CHECK(sim.speaker.file_plays);
    sim.core->sound_command("pause");
    CHECK(sim.speaker.file_plays);
    sim.core->sound_command("stop");
    CHECK(!sim.speaker.file_plays);
}

TEST_CASE("the bell and the uploaded sound never run together") {
    Simulation sim;
    sim.core->report(with_sound());
    sim.run(1);
    CHECK(sim.core->play_sound());
    sim.core->ring(5);
    CHECK(sim.motor.running);
    CHECK(!sim.speaker.file_plays);
    CHECK(sim.core->play_sound());
    CHECK(!sim.speaker.file_plays);
    sim.run(6);
    CHECK(!sim.speaker.file_plays);
    CHECK(sim.core->play_sound());
    CHECK(sim.speaker.file_plays);
}

TEST_CASE("an alarm ends the uploaded sound") {
    Simulation sim;
    sim.add(Simulation::at(7, 0));
    sim.core->report(with_sound());
    sim.run_until("06:59:58");
    CHECK(sim.core->play_sound());
    sim.run(3);
    CHECK(sim.motor.running);
    CHECK(!sim.speaker.file_plays);
}

TEST_CASE("the slide switch keeps the uploaded sound silent") {
    Simulation sim;
    sim.core->report(with_sound());
    sim.run(1);
    CHECK(sim.core->play_sound());
    sim.turn_switch(false);
    CHECK(!sim.speaker.file_plays);
    CHECK(sim.core->play_sound());
    CHECK(!sim.speaker.file_plays);
}

TEST_CASE("a press stops the uploaded sound and does nothing else") {
    Simulation sim;
    sim.core->report(with_sound());
    sim.core->start_setup_mode();
    sim.run(1);
    CHECK(sim.core->play_sound());
    sim.hold(12);
    CHECK(!sim.speaker.file_plays);
    CHECK(sim.core->view().setup_mode);
    sim.press();
    CHECK(!sim.core->view().setup_mode);
}

TEST_CASE("a press between two rings stops the uploaded sound too") {
    Simulation sim;
    sim.add(Simulation::at(7, 0));
    sim.core->report(with_sound());
    sim.run_until("07:00:40");
    REQUIRE(!sim.motor.running);
    CHECK(sim.core->play_sound());
    CHECK(sim.speaker.file_plays);
    sim.press();
    CHECK(!sim.speaker.file_plays);
    CHECK(sim.core->view().snooze_until);
}

TEST_CASE("the default face can be brought back unless a file is being uploaded") {
    Simulation sim;
    CHECK(sim.core->reset_face());
    CHECK(sim.files.resets == 1);
    sim.files.busy = true;
    CHECK(sim.core->reset_face().error().reason == std::string("busy"));
}

TEST_CASE("reports of the adapters appear in the view") {
    Simulation sim;
    sim.core->report(WifiStatus{true, "192.0.2.7", -60});
    sim.core->report(MqttStatus::Connected);
    sim.core->report(PairingCodes{"MT:X", "1234"});
    sim.core->report(UpdateStatus{50, "ok"});
    CHECK(sim.core->take_change());
    const View view = sim.core->view();
    CHECK(view.wifi.address == "192.0.2.7");
    CHECK(view.mqtt == MqttStatus::Connected);
    CHECK(view.pairing.digits == "1234");
    CHECK(view.update.progress == 50);
}

TEST_CASE("a brief Wi-Fi outage between views invalidates queued commands even on the same IP") {
    Simulation sim;
    const WifiStatus connected{true, "192.0.2.7", -60};
    sim.core->report(connected);
    const auto first = sim.core->view().wifi_session;
    sim.core->report(WifiStatus{true, connected.address, -72});
    CHECK(sim.core->wifi_session() == first);
    sim.core->report(WifiStatus{});
    CHECK(sim.core->wifi_session() != first);
    sim.core->report(connected);
    const auto second = sim.core->view().wifi_session;
    CHECK(second != first);
    sim.core->report(WifiStatus{true, "192.0.2.8", -72});
    CHECK(sim.core->wifi_session() != second);
}

TEST_CASE("every change is announced") {
    Simulation sim;
    sim.core->take_change();
    const auto announced = [&](const char *what, auto &&action) {
        CAPTURE(std::string(what));
        sim.clock.utc_ms = 1'800'000'000'000;  // so that no second begins meanwhile
        sim.core->tick(sim.button_down, sim.switch_on);
        sim.core->take_change();
        action();
        for (int i = 0; i < 4; ++i) {
            sim.clock.uptime_ms += 20;
            sim.core->tick(sim.button_down, sim.switch_on);
        }
        CHECK(sim.core->take_change());
        CHECK_FALSE(sim.core->take_change());
    };
    announced("ring", [&] { sim.core->ring(5); });
    announced("stop", [&] { sim.core->stop(); });
    announced("switch", [&] { sim.switch_on = false; });
    announced("switch", [&] { sim.switch_on = true; });
    announced("button", [&] { sim.button_down = true; });
    announced("button", [&] { sim.button_down = false; });
    announced("setup mode", [&] { sim.core->start_setup_mode(); });
    announced("alarm", [&] { sim.add(Simulation::at(1, 0)); });
    announced("alarm", [&] { REQUIRE(sim.core->remove_alarm(1)); });
    announced("settings", [&] { REQUIRE(sim.core->change_settings(sim.core->settings())); });
}

TEST_SUITE_END();

}  // namespace netbell
