#include "screen.h"

#include <algorithm>

#include "fonts/fonts.h"

namespace netbell {
namespace {

lv_obj_t *make_layer(lv_obj_t *parent) {
    lv_obj_t *layer = lv_obj_create(parent);
    lv_obj_remove_style_all(layer);
    lv_obj_set_size(layer, LV_PCT(100), LV_PCT(100));
    return layer;
}

const FaceEntry &find_face(const std::string &id) {
    const auto entry = std::ranges::find(faces(), id, &FaceEntry::id);
    return entry == faces().end() ? faces().front() : *entry;
}

FaceData face_data(const View &view) {
    FaceData data = {};
    data.now = *view.now;
    if (view.next_alarm) data.next_alarm = {view.next_alarm->when, view.next_alarm->name};
    data.snooze_until = view.snooze_until;
    data.ringing = view.ringing;
    data.switch_on = view.switch_on;
    return data;
}

const char *hint_text(Hint hint) {
    switch (hint) {
        case Hint::None: return "";
        case Hint::HoldForSetup: return "押し続けると\n設定モード";
        case Hint::ReleaseForSetup: return "離すと 設定モード\n押し続けると 初期化";
        case Hint::ConfirmReset: return "もう一度押すと 初期化\n設定とアラームが消えます";
    }
    return "";
}

}  // namespace

Screen::Screen(lv_obj_t *parent)
    : face_parent_(make_layer(parent)),
      no_time_(lv_label_create(parent)),
      setup_parent_(make_layer(parent)),
      notices_(parent, 3, 272),
      hint_(lv_label_create(parent)) {
    lv_obj_set_style_bg_color(parent, lv_color_black(), 0);
    lv_obj_set_style_text_color(parent, lv_color_white(), 0);
    lv_obj_set_scrollable(parent, false);

    lv_label_set_text(no_time_, "--:--");
    lv_obj_set_style_text_font(no_time_, &font_digits_120, 0);
    lv_obj_center(no_time_);

    lv_obj_set_style_text_font(hint_, &font_ja_24, 0);
    lv_obj_set_style_text_align(hint_, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_line_space(hint_, 10, 0);
    lv_obj_set_style_bg_color(hint_, lv_color_hex(0x263238), 0);
    lv_obj_set_style_bg_opa(hint_, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(hint_, 16, 0);
    lv_obj_set_style_pad_all(hint_, 28, 0);
    lv_obj_center(hint_);
    lv_obj_set_hidden(hint_, true);
}

void Screen::update(const View &view) {
    update_face(view);
    if (view.setup_mode) {
        if (!setup_panel_) setup_panel_.emplace(setup_parent_);
        setup_panel_->update(view);
    } else if (setup_panel_) {
        lv_obj_clean(setup_parent_);
        setup_panel_.reset();
    }
    update_notices(view);
    update_hint(view);
}

void Screen::update_face(const View &view) {
    lv_obj_set_hidden(no_time_, view.now.has_value());

    const FaceEntry *entry = view.now ? &find_face(view.settings.face) : nullptr;
    if (entry != shown_face_) {
        lv_obj_clean(face_parent_);
        face_.reset();
        shown_face_ = entry;
        if (entry) {
            face_ = entry->make();
            face_->create(face_parent_);
        }
    }
    if (face_) face_->update(face_data(view));
}

void Screen::update_notices(const View &view) {
    std::string name;
    if (view.active_alarm) name = view.active_alarm->empty() ? "アラーム" : *view.active_alarm;
    std::string connection;
    if (!view.wifi.connected) {
        connection = "Wi-Fi未接続";
    } else if (view.mqtt == MqttStatus::Connecting) {
        connection = "MQTT未接続";
    }
    std::string update;
    if (view.update.progress) update = "更新中 " + std::to_string(*view.update.progress) + "%";
    // In setup mode only two rows fit below the password of the LAN page.
    if (view.setup_mode && !name.empty() && !update.empty()) connection.clear();

    const lv_color_t warning = lv_color_hex(0xFFB74D);
    notices_.set(0, name, lv_color_white());
    notices_.set(1, connection, warning);
    notices_.set(2, update, warning);

    if (view.setup_mode) {
        lv_obj_align(notices_.widget(), LV_ALIGN_BOTTOM_MID, 0, -44);
    } else {
        lv_obj_align(notices_.widget(), LV_ALIGN_TOP_MID, 0, 92);
    }
}

void Screen::update_hint(const View &view) {
    const char *text = hint_text(view.hint);
    lv_obj_set_hidden(hint_, view.hint == Hint::None);
    if (std::string_view(text) != lv_label_get_text(hint_)) lv_label_set_text(hint_, text);
}

}  // namespace netbell
