#include "api.h"

#include <algorithm>
#include <cstdint>
#include <ctime>
#include <expected>
#include <memory>

#include "cJSON.h"
#include "core/text.h"

namespace netbell {
namespace {

struct Delete {
    void operator()(cJSON *json) const { cJSON_Delete(json); }
};
using Json = std::unique_ptr<cJSON, Delete>;

// An answer, or why the request was refused: the name of the field at fault, or another reason that
// docs/ble.md lists.
using Answer = std::expected<Json, std::string>;

Json make_answer() { return Json(cJSON_CreateObject()); }

// Reading values. Each function returns false if the JSON does not hold a fitting one.

bool read(const cJSON *json, bool &value) {
    value = cJSON_IsTrue(json);
    return cJSON_IsBool(json);
}

bool read(const cJSON *json, int &value) {
    if (!cJSON_IsNumber(json) || json->valuedouble != json->valueint) return false;
    value = json->valueint;
    return true;
}

bool read(const cJSON *json, std::string &value) {
    if (!cJSON_IsString(json)) return false;
    value = json->valuestring;
    return true;
}

bool read(const cJSON *json, Schedule &value) {
    const auto schedule = cJSON_IsString(json) ? parse_schedule(json->valuestring) : std::nullopt;
    if (schedule) value = *schedule;
    return schedule.has_value();
}

bool read(const cJSON *json, std::optional<Date> &value) {
    value = cJSON_IsString(json) ? parse_date(json->valuestring) : std::nullopt;
    return value || cJSON_IsNull(json);
}

bool read_weekdays(const cJSON *json, int &value) {
    if (!cJSON_IsArray(json)) return false;
    value = 0;
    const cJSON *item;
    cJSON_ArrayForEach(item, json) {
        int day;
        if (!read(item, day) || day < 0 || day > 6) return false;
        value |= 1 << day;
    }
    return true;
}

bool read_field(const cJSON *field, Alarm &alarm) {
    const std::string_view name = field->string;
    for (const AlarmNumber &number : kAlarmNumbers) {
        if (name == number.name) return read(field, alarm.*number.value);
    }
    if (name == "id") return read(field, alarm.id);
    if (name == "enabled") return read(field, alarm.enabled);
    if (name == "name") return read(field, alarm.name);
    if (name == "schedule") return read(field, alarm.schedule);
    if (name == "date") return read(field, alarm.date);
    if (name == "weekdays") return read_weekdays(field, alarm.weekdays);
    if (name == "paused_until") return read(field, alarm.paused_until);
    if (name == "snooze") return read(field, alarm.snooze);
    return false;
}

bool read_field(const cJSON *field, Settings &settings) {
    const std::string_view name = field->string;
    for (const TextSetting &setting : kTextSettings) {
        if (name == setting.name) return read(field, settings.*setting.value);
    }
    for (const NumberSetting &setting : kNumberSettings) {
        if (name == setting.name) return read(field, settings.*setting.value);
    }
    return false;
}

// The names of rejected fields live as long as the request.
template <class Target>
std::expected<void, Refusal> read_fields(const cJSON *json, Target &target) {
    const cJSON *field;
    cJSON_ArrayForEach(field, json) {
        if (cJSON_GetObjectItemCaseSensitive(json, field->string) != field) return std::unexpected(Refusal{"json"});
        if (!read_field(field, target)) return std::unexpected(Refusal{field->string});
    }
    return {};
}

// Writing values

std::string date_time(const std::tm &time) {
    char text[32];
    std::strftime(text, sizeof text, "%Y-%m-%dT%H:%M:%S", &time);
    return text;
}

void add(cJSON *json, const char *name, const std::string &value) {
    cJSON_AddStringToObject(json, name, value.c_str());
}

void add(cJSON *json, const char *name, const std::optional<std::string> &value) {
    if (value) {
        add(json, name, *value);
    } else {
        cJSON_AddNullToObject(json, name);
    }
}

void add(cJSON *json, const char *name, const std::optional<Date> &value) {
    add(json, name, value ? std::optional(to_string(*value)) : std::nullopt);
}

void add(cJSON *json, const char *name, const std::optional<std::tm> &value) {
    add(json, name, value ? std::optional(date_time(*value)) : std::nullopt);
}

cJSON *to_json(const Alarm &alarm) {
    cJSON *json = cJSON_CreateObject();
    cJSON_AddNumberToObject(json, "id", alarm.id);
    cJSON_AddBoolToObject(json, "enabled", alarm.enabled);
    add(json, "name", alarm.name);
    add(json, "schedule", std::string(to_string(alarm.schedule)));
    add(json, "date", alarm.date);
    cJSON *weekdays = cJSON_AddArrayToObject(json, "weekdays");
    for (int day = 0; day < 7; ++day) {
        if (alarm.weekdays >> day & 1) cJSON_AddItemToArray(weekdays, cJSON_CreateNumber(day));
    }
    add(json, "paused_until", alarm.paused_until);
    cJSON_AddBoolToObject(json, "snooze", alarm.snooze);
    for (const AlarmNumber &number : kAlarmNumbers) {
        cJSON_AddNumberToObject(json, number.name, alarm.*number.value);
    }
    return json;
}

const char *to_text(MqttStatus status) {
    switch (status) {
        case MqttStatus::Off: return "off";
        case MqttStatus::Connecting: return "connecting";
        case MqttStatus::Connected: return "connected";
    }
    return "";
}

// The operations

Answer get_status(Core &core, const cJSON *) {
    const View view = core.view();
    Json answer = make_answer();
    cJSON *status = cJSON_AddObjectToObject(answer.get(), "status");
    add(status, "time", view.now);
    if (view.next_alarm) {
        cJSON *next = cJSON_AddObjectToObject(status, "next_alarm");
        add(next, "time", date_time(view.next_alarm->when));
        add(next, "name", view.next_alarm->name);
    } else {
        cJSON_AddNullToObject(status, "next_alarm");
    }
    add(status, "active_alarm", view.active_alarm);
    add(status, "snooze_until", view.snooze_until);
    if (view.snooze_minutes) cJSON_AddNumberToObject(status, "snooze_minutes", *view.snooze_minutes);
    else cJSON_AddNullToObject(status, "snooze_minutes");
    cJSON_AddNumberToObject(status, "alarm_revision", core.alarm_revision());
    cJSON_AddBoolToObject(status, "ringing", view.ringing);
    cJSON_AddBoolToObject(status, "switch", view.switch_on);

    cJSON_AddBoolToObject(status, "wifi", view.wifi.connected);
    add(status, "address", view.wifi.address);
    cJSON_AddNumberToObject(status, "signal", view.wifi.signal);
    add(status, "mqtt", std::string(to_text(view.mqtt)));

    add(status, "face", view.files.face);
    cJSON_AddBoolToObject(status, "sound", view.files.has_sound);
    cJSON_AddBoolToObject(status, "playing_sound", view.playing_sound);
    cJSON_AddBoolToObject(status, "setup_mode", view.setup_mode);
    if (view.update.progress) cJSON_AddNumberToObject(status, "update_progress", *view.update.progress);
    else cJSON_AddNullToObject(status, "update_progress");
    add(status, "version", core.device().version);
    add(status, "last_update", view.update.last_result);
    cJSON_AddNumberToObject(status, "uptime", static_cast<double>(core.uptime() / 1000));
    add(status, "restart_reason", core.device().restart_reason);
    return answer;
}

Answer get_settings(Core &core, const cJSON *) {
    Json answer = make_answer();
    cJSON *settings = cJSON_AddObjectToObject(answer.get(), "settings");
    for (const TextSetting &setting : kTextSettings) {
        if (!setting.secret) add(settings, setting.name, core.settings().*setting.value);
    }
    for (const NumberSetting &setting : kNumberSettings) {
        cJSON_AddNumberToObject(settings, setting.name, core.settings().*setting.value);
    }
    return answer;
}

Answer set_settings(Core &core, const cJSON *request) {
    const cJSON *json = cJSON_GetObjectItemCaseSensitive(request, "settings");
    if (!cJSON_IsObject(json)) return std::unexpected("settings");
    Settings settings = core.settings();
    if (const auto result = read_fields(json, settings); !result) return std::unexpected(result.error().reason);
    if (const auto result = core.change_settings(settings); !result) return std::unexpected(result.error().reason);
    return make_answer();
}

Answer get_alarms(Core &core, const cJSON *) {
    Json answer = make_answer();
    cJSON *alarms = cJSON_AddArrayToObject(answer.get(), "alarms");
    for (const Alarm &alarm : core.alarms()) cJSON_AddItemToArray(alarms, to_json(alarm));
    cJSON_AddNumberToObject(answer.get(), "alarm_revision", core.alarm_revision());
    return answer;
}

// Editing and checking the ID both run in the core task. A deletion followed by a
// new alarm in the same slot must not turn an old editor into one for the new alarm.
bool same_alarm(const Core &core, int id, const cJSON *request) {
    const cJSON *revision = cJSON_GetObjectItemCaseSensitive(request, "alarm_revision");
    if (!revision) return true;  // clients may still send just the ID
    if (!cJSON_IsNumber(revision)) return false;
    const double number = revision->valuedouble;
    if (!(number >= 0 && number <= core.alarm_revision())) return false;
    const auto value = static_cast<std::uint64_t>(number);
    return number == value && core.same_alarm_since(id, value);
}

// An alarm with an ID changes the one that has it, any other alarm is a new one.
Answer put_alarm(Core &core, const cJSON *request) {
    const cJSON *json = cJSON_GetObjectItemCaseSensitive(request, "alarm");
    if (!cJSON_IsObject(json)) return std::unexpected("alarm");
    int target = 0;
    if (const cJSON *field = cJSON_GetObjectItemCaseSensitive(json, "id")) {
        if (!read(field, target) || target == 0) return std::unexpected("id");
    }
    if (!same_alarm(core, target, request)) return std::unexpected("alarm_revision");
    const auto id = core.put_alarm(target, [&](Alarm &alarm) { return read_fields(json, alarm); });
    if (!id) return std::unexpected(id.error().reason);
    Json answer = make_answer();
    cJSON_AddNumberToObject(answer.get(), "id", *id);
    return answer;
}

Answer delete_alarm(Core &core, const cJSON *request) {
    int id;
    if (!read(cJSON_GetObjectItemCaseSensitive(request, "id"), id)) return std::unexpected("id");
    if (!same_alarm(core, id, request)) return std::unexpected("alarm_revision");
    if (const auto result = core.remove_alarm(id); !result) return std::unexpected(result.error().reason);
    return make_answer();
}

Answer ring(Core &core, const cJSON *request) {
    int seconds;
    if (!read(cJSON_GetObjectItemCaseSensitive(request, "seconds"), seconds) || seconds < 0) {
        return std::unexpected("seconds");
    }
    core.ring(seconds);
    return make_answer();
}

Answer stop(Core &core, const cJSON *) {
    core.stop();
    return make_answer();
}

Answer snooze(Core &core, const cJSON *) {
    if (const auto result = core.snooze(); !result) return std::unexpected(result.error().reason);
    return make_answer();
}

Answer play_sound(Core &core, const cJSON *) {
    if (const auto result = core.play_sound(); !result) return std::unexpected(result.error().reason);
    return make_answer();
}

Answer stop_sound(Core &core, const cJSON *) {
    core.stop_sound();
    return make_answer();
}

Answer reset_face(Core &core, const cJSON *) {
    if (const auto result = core.reset_face(); !result) return std::unexpected(result.error().reason);
    return make_answer();
}

struct Operation {
    std::string_view name;
    Answer (*run)(Core &core, const cJSON *request);
};
constexpr Operation kOperations[] = {
    {"get_status", get_status}, {"get_settings", get_settings}, {"set_settings", set_settings},
    {"get_alarms", get_alarms}, {"put_alarm", put_alarm},       {"delete_alarm", delete_alarm},
    {"ring", ring},             {"stop", stop},                 {"play_sound", play_sound},
    {"stop_sound", stop_sound}, {"reset_face", reset_face},     {"snooze", snooze},
};

Answer carry_out(Core &core, std::string_view request) {
    if (request.size() > 8192 || !may_be_json_object(request)) return std::unexpected("json");
    const Json json(cJSON_ParseWithLength(request.data(), request.size()));
    if (!cJSON_IsObject(json.get())) return std::unexpected("json");
    const cJSON *field;
    cJSON_ArrayForEach(field, json.get()) {
        if (cJSON_GetObjectItemCaseSensitive(json.get(), field->string) != field) return std::unexpected("json");
    }
    std::string name;
    read(cJSON_GetObjectItemCaseSensitive(json.get(), "op"), name);
    const auto operation = std::ranges::find(kOperations, name, &Operation::name);
    if (operation == std::end(kOperations)) return std::unexpected("op");
    return operation->run(core, json.get());
}

}  // namespace

std::string answer(Core &core, std::string_view request) {
    Answer result = carry_out(core, request);
    const Json json = result ? *std::move(result) : make_answer();
    cJSON_AddBoolToObject(json.get(), "ok", result.has_value());
    if (!result) add(json.get(), "error", result.error());

    const std::unique_ptr<char, void (*)(void *)> text(cJSON_PrintUnformatted(json.get()), cJSON_free);
    return text.get();
}

}  // namespace netbell
