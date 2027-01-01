#include "face_info.h"

#include <chrono>

namespace netbell {
namespace {

std::chrono::sys_days day_of(const std::tm &time) {
    return std::chrono::year(time.tm_year + 1900) / (time.tm_mon + 1) / time.tm_mday;
}

std::string next_alarm_text(const std::tm &when, const std::tm &now) {
    const auto days = (day_of(when) - day_of(now)).count();
    if (days == 0) return "アラーム " + time_text(when);
    if (days == 1) return "アラーム 明日 " + time_text(when);
    return "アラーム " + std::to_string(when.tm_mon + 1) + "/" + std::to_string(when.tm_mday) + " " + time_text(when);
}

}  // namespace

std::string date_text(const std::tm &time) {
    static constexpr const char *kWeekdays[] = {"日", "月", "火", "水", "木", "金", "土"};
    return std::to_string(time.tm_mon + 1) + "月" + std::to_string(time.tm_mday) + "日(" + kWeekdays[time.tm_wday] +
           ")";
}

std::string time_text(const std::tm &time) {
    return std::to_string(time.tm_hour) + (time.tm_min < 10 ? ":0" : ":") + std::to_string(time.tm_min);
}

FaceInfo::FaceInfo(lv_obj_t *parent, int width) : rows_(parent, 3, width) {}

void FaceInfo::update(const FaceData &data) {
    const lv_color_t normal = lv_color_hex(0xE0E0E0);
    const lv_color_t dim = lv_color_hex(0xA0A0A0);
    const lv_color_t special = lv_color_hex(0xFFB74D);

    std::string state;
    if (!data.switch_on) state = "ベルはOFF";
    if (data.snooze_until) state = time_text(*data.snooze_until) + "までスヌーズ";
    rows_.set(0, state, special);
    const bool show_next = data.now && data.next_alarm;
    rows_.set(1, show_next ? next_alarm_text(data.next_alarm->when, *data.now) : "", normal);
    rows_.set(2, show_next ? data.next_alarm->name : "", dim);
}

}  // namespace netbell
