#pragma once

#include <cstdint>
#include <ctime>
#include <expected>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/alarm.h"
#include "core/ports.h"
#include "core/refusal.h"
#include "core/settings.h"

namespace netbell {

// What is known about the device when the firmware starts.
struct Device {
    std::string default_identifier;
    std::string new_lan_password;  // becomes the password if there is none yet
    std::string version;
    std::string restart_reason;
    std::uint64_t alarm_revision_seed = 0;  // fresh random value at each boot
};

// What the adapters report about their part.
struct WifiStatus {
    bool connected = false;
    std::string address;
    int signal = 0;  // dBm
    bool operator==(const WifiStatus &) const = default;
};
enum class MqttStatus { Off, Connecting, Connected };
struct PairingCodes {
    std::string qr;      // the text in the QR code
    std::string digits;
    bool operator==(const PairingCodes &) const = default;
};
struct UpdateStatus {
    std::optional<int> progress;  // in percent, while an update is being installed
    std::string last_result;
    bool operator==(const UpdateStatus &) const = default;
};
struct FileStatus {
    std::string face;      // its name
    int face_version = 0;  // changes with every new face
    bool has_sound = false;
    bool operator==(const FileStatus &) const = default;
};

// What the button is about to do.
enum class Hint {
    None,
    HoldForSetup,     // go on holding to start setup mode
    ReleaseForSetup,  // let go to start setup mode
    ConfirmReset,     // press again to erase everything
};

// Everything there is to show or to send. A copy, so any task may keep it.
struct View {
    struct NextAlarm {
        std::tm when;
        std::string name;
    };
    std::optional<std::tm> now;  // local time, empty while the time is unknown
    std::optional<NextAlarm> next_alarm;
    std::optional<std::string> active_alarm;  // its name
    std::optional<std::tm> snooze_until;
    std::optional<int> snooze_minutes;  // duration offered now, empty if unavailable
    bool ringing = false;
    bool playing_sound = false;  // the uploaded file, not setup tones
    bool switch_on = false;
    Hint hint = Hint::None;
    bool setup_mode = false;
    WifiStatus wifi;
    std::uint32_t wifi_session = 0;  // changes even if Wi-Fi goes down and back up between views
    MqttStatus mqtt = MqttStatus::Off;
    PairingCodes pairing;
    UpdateStatus update;
    FileStatus files;
    Settings settings;
};

// The one interface to everything the clock does. It knows nothing of the paths that requests come from.
// All calls have to come from one task.
class Core {
public:
    struct Ports {
        Clock &clock;
        Motor &motor;
        Speaker &speaker;
        Storage &storage;
        Files &files;
        System &system;
    };

    Core(const Ports &ports, Device device);
    ~Core();

    // To be called every 20 ms, for the first time before anything else.
    void tick(bool button_down, bool switch_on);

    // The bell. A command is a whole number of seconds or "stop", anything else is ignored.
    void ring_command(std::string_view command);
    void ring(std::int64_t seconds);
    void stop();
    std::expected<void, Refusal> snooze();

    // The uploaded sound. A command is "play" or "stop", anything else is ignored. While the bell rings or
    // the switch is off, nothing plays.
    void sound_command(std::string_view command);
    std::expected<void, Refusal> play_sound();
    void stop_sound();

    std::expected<void, Refusal> reset_face();

    // Settings and alarms. A change is checked as a whole before any of it is stored.
    const Settings &settings() const;
    std::expected<void, Refusal> change_settings(const Settings &settings);
    std::vector<Alarm> alarms() const;
    std::uint64_t alarm_revision() const;
    // False if the clock restarted or the ID was reused since the caller read the list.
    bool same_alarm_since(int id, std::uint64_t revision) const;
    std::expected<int, Refusal> put_alarm(const Alarm &alarm);  // without an ID, it adds a new one
    // Apply a partial change to the alarm as it stands after processing any due rings.
    using AlarmEdit = std::function<std::expected<void, Refusal>(Alarm &)>;
    std::expected<int, Refusal> put_alarm(int id, const AlarmEdit &edit);
    std::expected<void, Refusal> remove_alarm(int id);

    // Setup mode ends by itself 10 minutes after the last activity.
    void start_setup_mode();
    void report_activity();
    void report_step(bool success);  // a step in setup mode is over, such as connecting to Wi-Fi

    void report(const WifiStatus &status);
    void report(MqttStatus status);
    void report(const PairingCodes &codes);
    void report(const UpdateStatus &status);
    void report(const FileStatus &status);

    // Whether a firmware update may restart the clock now.
    bool may_restart(bool automatic);

    const Device &device() const;
    Millis uptime() const;
    std::uint32_t wifi_session() const;
    View view() const;
    bool take_change();  // true if the view has changed since the last call

private:
    struct State;
    std::unique_ptr<State> state_;
};

}  // namespace netbell
