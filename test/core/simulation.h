#pragma once

#include <doctest/doctest.h>

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <ostream>
#include <string>
#include <utility>
#include <vector>

#include "core/core.h"
#include "core/time_zone.h"

namespace netbell {

struct FakeClock : Clock {
    Millis uptime() const override { return uptime_ms; }
    std::optional<Seconds> utc() const override {
        return utc_ms ? std::optional(*utc_ms / 1000) : std::nullopt;
    }
    void advance(Millis ms) {
        uptime_ms += ms;
        if (utc_ms) *utc_ms += ms;
    }
    Millis uptime_ms = 0;
    std::optional<Millis> utc_ms;
};

// One ring of the bell: the time on the clock when it started, and its length to half a second
struct Ring {
    std::string start;
    double seconds;
    bool operator==(const Ring &) const = default;
};
using Rings = std::vector<Ring>;
std::ostream &operator<<(std::ostream &out, const Rings &rings);

struct FakeMotor : Motor {
    explicit FakeMotor(const FakeClock &with_clock) : clock(with_clock) {}
    void start(int with_strength) override;
    void stop() override;

    const FakeClock &clock;
    bool running = false;
    int strength = -1;
    std::string start_time;
    Millis start_ms = 0;
    Rings rings;
};

struct FakeSpeaker : Speaker {
    void play(Sound sound, int with_volume) override {
        sounds.push_back(sound);
        volume = with_volume;
        playing = true;
        file_plays = false;
    }
    void play_file(int with_volume) override {
        ++files_played;
        volume = with_volume;
        file_plays = true;
    }
    bool playing_file() const override { return file_plays; }
    void stop() override { playing = file_plays = false; }
    std::vector<Sound> sounds;
    int volume = -1;
    bool playing = false;
    int files_played = 0;
    bool file_plays = false;
};

struct FakeFiles : Files {
    bool reset_face() override {
        if (!busy) ++resets;
        return !busy;
    }
    bool busy = false;
    int resets = 0;
};

struct FakeStorage : Storage {
    std::optional<std::string> load(const std::string &key) override {
        const auto value = values.find(key);
        return value == values.end() ? std::nullopt : std::optional(value->second);
    }
    bool save(const std::string &key, const std::string &value) override {
        if (!works) return false;
        ++saves;
        values[key] = value;
        return true;
    }
    bool erase(const std::string &key) override {
        if (!works) return false;
        values.erase(key);
        return true;
    }
    std::map<std::string, std::string> values;
    bool works = true;
    int saves = 0;
};

struct FakeSystem : System {
    void factory_reset() override { ++resets; }
    int resets = 0;
};

// A whole clock on the PC: the real core with everything around it replaced. Its time runs only while
// a test calls run() or one of its relatives.
class Simulation {
public:
    // The local time is that of Japan. 28 December 2026 is a Monday.
    explicit Simulation(const std::string &time = "2026-12-28 06:00:00");

    void run(double seconds);
    void run_until(const std::string &time);  // such as 2026-12-29 07:00:00, or only 07:00:00

    std::string time() const;
    void set_time(const std::string &time);  // as SNTP does it
    void move_time(double seconds);

    // A restart keeps the time. After a power cut, it is unknown until set_time().
    void restart(double seconds_off = 2);
    void cut_power();

    void press() { hold(0.1); }
    void hold(double seconds);
    void turn_switch(bool on);

    // What the bell did since the last call. A ring that still goes on is not among them.
    Rings rings() { return std::exchange(motor.rings, {}); }

    int add(const Alarm &alarm);  // returns its ID
    Alarm alarm(int id) const;

    static Alarm at(int hour, int minute);
    static Alarm on_weekdays(int hour, int minute, int weekdays = 0b1111111);

    FakeClock clock;
    FakeMotor motor{clock};
    FakeSpeaker speaker;
    FakeStorage storage;
    FakeSystem system;
    FakeFiles files;
    bool button_down = false;
    bool switch_on = true;
    std::unique_ptr<Core> core;

private:
    void start();
    void tick();
    Millis step(Millis longest);

    std::uint64_t boot_number_ = 0;
    bool idle_ = false;
    int quick_steps_ = 0;  // left until the core has noticed a change of the button or the switch
    bool old_button_down_ = false;
    bool old_switch_on_ = true;
};

}  // namespace netbell
