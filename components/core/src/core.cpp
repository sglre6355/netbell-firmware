#include "core/core.h"

#include <algorithm>
#include <cstdlib>
#include <tuple>
#include <utility>

#include "active_alarm.h"
#include "alarm_book.h"
#include "bell.h"
#include "core/time_zone.h"
#include "debounced.h"
#include "settings_store.h"
#include "core/text.h"

namespace netbell {
namespace {

constexpr Millis kSecond = 1000;
constexpr Millis kMinute = 60 * kSecond;

constexpr Millis kHoldToEndAlarm = 3 * kSecond;
constexpr Millis kHoldForSetup = 3 * kSecond;
constexpr Millis kHoldForReset = 20 * kSecond;
constexpr Millis kTimeToConfirmReset = 10 * kSecond;
constexpr Millis kSetupTimeout = 10 * kMinute;
constexpr Seconds kNoRestartBeforeAlarm = 10 * 60;

const std::string kActiveAlarmKey = "active_alarm";

}  // namespace

struct Core::State {
    State(const Ports &with_ports, Device with_device)
        : ports(with_ports),
          device(std::move(with_device)),
          settings(ports.storage, device),
          zone(*TimeZone::parse(settings.get().time_zone)),
          alarms(ports.storage, device.alarm_revision_seed),
          interrupted_alarm(ports.storage.load(kActiveAlarmKey)),
          bell(ports.motor) {}

    const Ports ports;
    const Device device;
    SettingsStore settings;
    TimeZone zone;
    bool changed = true;  // since the last take_change()

    // Alarms and bell
    AlarmBook alarms;
    std::optional<Seconds> settled_until;  // all alarms up to this time have been dealt with
    std::optional<AlarmBook::Next> cached_next;  // invalidated by every alarm or time zone edit
    std::optional<ActiveAlarm> active;
    Seconds saved_round_start = 0;  // of the active alarm, as it was stored last
    std::optional<std::string> interrupted_alarm;  // from before a restart, until the time is known
    Bell bell;

    // Button, switch and setup mode
    struct Press {
        enum class Use { EndsAlarm, StartsSetupOrReset, Nothing };
        Millis start;
        Use use;  // what holding on does
    };
    Debounced button;
    Debounced slide_switch;
    std::optional<Press> press;
    std::optional<Millis> reset_question_ends;
    std::optional<Millis> setup_ends;
    std::tuple<bool, bool, Hint, bool, bool, bool, bool> visible;

    // Reports
    WifiStatus wifi;
    std::uint32_t wifi_session = 0;
    MqttStatus mqtt = MqttStatus::Off;
    PairingCodes pairing;
    UpdateStatus update;
    FileStatus files;

    Millis now() const { return ports.clock.uptime(); }

    void advance();
    std::optional<AlarmBook::Next> next_at(Seconds utc) const {
        // A read can fall between a clock change and the next tick. Never advance the schedule here.
        if (cached_next && settled_until == utc) return cached_next;
        return alarms.next(zone, utc);
    }
    void start_ring(std::int64_t seconds);
    void save_active_alarm();
    bool snooze();
    void end_alarm();
    void end_alarm(int id);
    void on_press();
    void on_hold();
    Hint hint() const;
    void play(Sound sound);
    void stop_sound();

    template <class Status>
    void report(Status &old, const Status &status) {
        if (old == status) return;
        old = status;
        changed = true;
    }
};

// Brings the bell and the alarms up to the present. Every request does this first, so that none
// overtakes an alarm that is due already.
void Core::State::advance() {
    const auto utc = ports.clock.utc();
    const bool new_second = utc && utc != settled_until;
    // Once settled, no schedule can change before the next occurrence, unless time goes backwards.
    // Ring lengths and snoozes still run on every tick.
    const bool check_schedule = new_second && (!cached_next || utc < settled_until || *utc >= cached_next->moment);

    bell.update(now());
    if (!slide_switch.state()) {
        bell.stop();
        end_alarm();
        stop_sound();
    }
    if (new_second) {
        changed = true;
        if (interrupted_alarm) {
            active = ActiveAlarm::resume(*interrupted_alarm, now(), *utc);
            if (!active || !alarms.find(active->alarm().id)) end_alarm();
            interrupted_alarm.reset();
        }
        if (check_schedule && slide_switch.state()) {
            if (const Alarm *due = alarms.due(zone, *utc)) active.emplace(*due, now());
        }
    }

    // All of this is stored before the motor starts, because its start could pull down the supply and
    // restart the clock. The ring then counts as done.
    const bool ring = active && active->start_ring(now());
    const bool time_moved =
        active && new_second && std::abs(active->round_start(now(), *utc) - saved_round_start) > 2;
    if (ring || time_moved) save_active_alarm();
    if (check_schedule) {
        alarms.settle(zone, *utc);
        cached_next = alarms.next(zone, *utc);
    }
    if (new_second) settled_until = utc;

    if (ring) start_ring(active->alarm().ring_seconds);
    if (active && active->is_over(now())) end_alarm();
}

void Core::State::start_ring(std::int64_t seconds) {
    ports.speaker.stop();
    bell.ring(seconds, settings.get().bell_strength, now());
}

void Core::State::save_active_alarm() {
    const auto utc = ports.clock.utc();
    if (!utc) return;
    saved_round_start = active->round_start(now(), *utc);
    ports.storage.save(kActiveAlarmKey, active->save(now(), *utc));
}

void Core::State::end_alarm() {
    if (!active && !interrupted_alarm) return;
    active.reset();
    interrupted_alarm.reset();
    ports.storage.erase(kActiveAlarmKey);
}

// Ends the alarm if it is this one.
void Core::State::end_alarm(int id) {
    const int active_id = active              ? active->alarm().id
                          : interrupted_alarm ? Record(*interrupted_alarm).number("id").value_or(0)
                                              : 0;
    if (active_id != id) return;
    bell.stop();
    end_alarm();
}

bool Core::State::snooze() {
    if (!active || !active->start_snooze(now())) return false;
    bell.stop();
    stop_sound();
    save_active_alarm();
    changed = true;
    return true;
}

void Core::State::on_press() {
    press = {now(), Press::Use::Nothing};
    if (bell.ringing() || active) {
        if (active) {
            press->use = Press::Use::EndsAlarm;
            if (snooze()) return;
        }
        bell.stop();
        stop_sound();
        if (active && !active->snooze_left(now())) end_alarm();
    } else if (ports.speaker.playing_file()) {
        stop_sound();
    } else if (reset_question_ends) {
        ports.system.factory_reset();
    } else if (setup_ends) {
        setup_ends.reset();
    } else {
        press->use = Press::Use::StartsSetupOrReset;
    }
}

void Core::State::on_hold() {
    const Millis held = now() - press->start;
    if (press->use == Press::Use::EndsAlarm && held >= kHoldToEndAlarm) {
        press->use = Press::Use::Nothing;
        bell.stop();
        end_alarm();
    } else if (press->use == Press::Use::StartsSetupOrReset && held >= kHoldForReset) {
        press->use = Press::Use::Nothing;
        reset_question_ends = now() + kTimeToConfirmReset;
    }
}

Hint Core::State::hint() const {
    if (reset_question_ends) return Hint::ConfirmReset;
    if (!press || press->use != Press::Use::StartsSetupOrReset) return Hint::None;
    return now() - press->start < kHoldForSetup ? Hint::HoldForSetup : Hint::ReleaseForSetup;
}

// Outside setup mode the speaker is silent. It is so during a ring too, because the motor and the
// speaker together could pull down the supply.
void Core::State::play(Sound sound) {
    if (setup_ends && !bell.ringing()) ports.speaker.play(sound, settings.get().volume);
}

void Core::State::stop_sound() {
    if (ports.speaker.playing_file()) ports.speaker.stop();
}

Core::Core(const Ports &ports, Device device) : state_(std::make_unique<State>(ports, std::move(device))) {}
Core::~Core() = default;

void Core::tick(bool button_down, bool switch_on) {
    State &s = *state_;
    if (s.reset_question_ends && s.now() >= *s.reset_question_ends) s.reset_question_ends.reset();
    s.slide_switch.update(switch_on);
    if (s.button.update(button_down)) {
        if (s.button.state()) {
            s.on_press();
        } else {
            if (s.press) s.on_hold();  // a threshold can fall exactly on the release tick
            if (s.hint() == Hint::ReleaseForSetup) start_setup_mode();
            s.press.reset();
        }
    }
    if (s.press) s.on_hold();
    if (s.setup_ends && s.now() >= *s.setup_ends) s.setup_ends.reset();
    s.advance();

    const bool snoozing = s.active && s.active->snooze_left(s.now());
    const auto visible = std::tuple(s.bell.ringing(), s.slide_switch.state(), s.hint(),
                                    s.setup_ends.has_value(), s.active.has_value(), snoozing,
                                    s.ports.speaker.playing_file());
    if (visible != std::exchange(s.visible, visible)) s.changed = true;
}

void Core::ring_command(std::string_view command) {
    if (command == "stop") return stop();
    std::int64_t seconds = 0;
    for (const char c : command) {
        if (c < '0' || c > '9') return;
        seconds = std::min(seconds * 10 + (c - '0'), Bell::kLongestRing);
    }
    if (!command.empty()) ring(seconds);
}

void Core::ring(std::int64_t seconds) {
    state_->advance();
    if (state_->slide_switch.state()) state_->start_ring(seconds);
}

void Core::stop() {
    state_->advance();
    state_->bell.stop();
    state_->end_alarm();
}

std::expected<void, Refusal> Core::snooze() {
    state_->advance();
    if (!state_->snooze()) return std::unexpected(Refusal{"no_snooze"});
    return {};
}

void Core::sound_command(std::string_view command) {
    if (command == "play") static_cast<void>(play_sound());
    if (command == "stop") stop_sound();
}

std::expected<void, Refusal> Core::play_sound() {
    state_->advance();
    if (!state_->files.has_sound) return std::unexpected(Refusal{"sound"});
    if (state_->slide_switch.state() && !state_->bell.ringing()) {
        state_->ports.speaker.play_file(state_->settings.get().volume);
    }
    return {};
}

void Core::stop_sound() { state_->stop_sound(); }

std::expected<void, Refusal> Core::reset_face() {
    if (!state_->ports.files.reset_face()) return std::unexpected(Refusal{"busy"});
    return {};
}

const Settings &Core::settings() const { return state_->settings.get(); }

std::expected<void, Refusal> Core::change_settings(const Settings &settings) {
    state_->advance();
    const auto result = state_->settings.change(settings);
    state_->zone = *TimeZone::parse(state_->settings.get().time_zone);
    state_->cached_next.reset();
    state_->changed = true;
    report_activity();
    return result;
}

std::vector<Alarm> Core::alarms() const { return state_->alarms.all(); }

std::uint64_t Core::alarm_revision() const { return state_->alarms.revision(); }

bool Core::same_alarm_since(int id, std::uint64_t revision) const {
    return state_->alarms.same_alarm_since(id, revision);
}

std::expected<int, Refusal> Core::put_alarm(const Alarm &alarm) {
    return put_alarm(alarm.id, [&](Alarm &target) -> std::expected<void, Refusal> {
        target = alarm;
        return {};
    });
}

std::expected<int, Refusal> Core::put_alarm(int target_id, const AlarmEdit &edit) {
    state_->advance();
    const Alarm *old = state_->alarms.find(target_id);
    if (target_id && !old) return std::unexpected(Refusal{"id"});
    Alarm alarm = old ? *old : Alarm{};
    if (const auto result = edit(alarm); !result) return std::unexpected(result.error());
    if (alarm.id != target_id) return std::unexpected(Refusal{"id"});
    const bool switched_off = old && old->enabled && !alarm.enabled;
    const auto id = state_->alarms.put(std::move(alarm), state_->zone, state_->ports.clock.utc());
    if (id) state_->cached_next.reset();
    if (id && switched_off) state_->end_alarm(*id);
    state_->changed = true;
    report_activity();
    return id;
}

std::expected<void, Refusal> Core::remove_alarm(int id) {
    state_->advance();
    const auto result = state_->alarms.remove(id);
    if (result) {
        state_->cached_next.reset();
        state_->end_alarm(id);
    }
    state_->changed = true;
    report_activity();
    return result;
}

void Core::start_setup_mode() {
    const bool was_on = state_->setup_ends.has_value();
    state_->setup_ends = state_->now() + kSetupTimeout;
    if (!was_on) state_->play(Sound::SetupStarted);
}

void Core::report_activity() {
    if (state_->setup_ends) state_->setup_ends = state_->now() + kSetupTimeout;
}

void Core::report_step(bool success) { state_->play(success ? Sound::Success : Sound::Failure); }

void Core::report(const WifiStatus &status) {
    const auto &old = state_->wifi;
    if (status.connected != old.connected || status.address != old.address) ++state_->wifi_session;
    state_->report(state_->wifi, status);
}

std::uint32_t Core::wifi_session() const { return state_->wifi_session; }

void Core::report(MqttStatus status) { state_->report(state_->mqtt, status); }
void Core::report(const PairingCodes &codes) { state_->report(state_->pairing, codes); }
void Core::report(const UpdateStatus &status) { state_->report(state_->update, status); }
void Core::report(const FileStatus &status) { state_->report(state_->files, status); }

bool Core::may_restart(bool automatic) {
    state_->advance();
    if (state_->bell.ringing() || state_->active || (automatic && state_->setup_ends)) return false;
    const auto utc = state_->ports.clock.utc();
    const auto next = utc ? state_->next_at(*utc) : std::nullopt;
    return !next || next->moment - *utc > kNoRestartBeforeAlarm;
}

const Device &Core::device() const { return state_->device; }

Millis Core::uptime() const { return state_->now(); }

View Core::view() const {
    const State &s = *state_;
    View view;
    if (const auto utc = s.ports.clock.utc()) {
        view.now = s.zone.local(*utc);
        if (const auto next = s.next_at(*utc)) {
            view.next_alarm = {s.zone.local(next->moment), next->alarm->name};
        }
    }
    if (s.active && s.active->snooze_left(s.now())) view.snooze_until = s.zone.local(s.saved_round_start);
    if (s.active) {
        view.active_alarm = s.active->alarm().name;
        view.snooze_minutes = s.active->snooze_minutes(s.now());
    }
    view.ringing = s.bell.ringing();
    view.playing_sound = s.ports.speaker.playing_file();
    view.switch_on = s.slide_switch.state();
    view.hint = s.hint();
    view.setup_mode = s.setup_ends.has_value();
    view.wifi = s.wifi;
    view.wifi_session = s.wifi_session;
    view.mqtt = s.mqtt;
    view.pairing = s.pairing;
    view.update = s.update;
    view.files = s.files;
    view.settings = s.settings.get();
    return view;
}

bool Core::take_change() { return std::exchange(state_->changed, false); }

}  // namespace netbell
