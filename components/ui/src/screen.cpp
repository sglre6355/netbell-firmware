#include "screen.h"

#include <utility>

#include "fonts/fonts.h"

namespace netbell {
namespace {

// How much of the picture's brightness the shade takes away at 0 %. The time has to stay readable.
constexpr int kDarkestShadePercent = 75;

lv_obj_t *make_layer(lv_obj_t *parent) {
    lv_obj_t *layer = lv_obj_create(parent);
    lv_obj_remove_style_all(layer);
    lv_obj_set_size(layer, LV_PCT(100), LV_PCT(100));
    return layer;
}

FaceData face_data(const View &view) {
    FaceData data = {};
    data.now = view.now;
    if (view.next_alarm) data.next_alarm = {view.next_alarm->when, view.next_alarm->name};
    data.snooze_until = view.snooze_until;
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

Screen::Screen(lv_obj_t *parent, GetFace get_face)
    : get_face_(std::move(get_face)),
      face_parent_(make_layer(parent)),
      setup_parent_(make_layer(parent)),
      notices_(parent, 3, 272),
      hint_(lv_label_create(parent)),
      shade_(make_layer(parent)) {
    lv_obj_set_style_bg_color(parent, lv_color_black(), 0);
    lv_obj_set_style_text_color(parent, lv_color_white(), 0);
    lv_obj_set_scrollable(parent, false);

    lv_obj_set_style_text_font(hint_, &font_ja_24, 0);
    lv_obj_set_style_text_align(hint_, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_line_space(hint_, 10, 0);
    lv_obj_set_style_bg_color(hint_, lv_color_hex(0x263238), 0);
    lv_obj_set_style_bg_opa(hint_, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(hint_, 16, 0);
    lv_obj_set_style_pad_all(hint_, 28, 0);
    lv_obj_center(hint_);
    lv_obj_set_hidden(hint_, true);

    lv_obj_set_style_bg_color(shade_, lv_color_black(), 0);
    lv_obj_set_hidden(shade_, true);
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
    update_shade(view);
}

void Screen::update_face(const View &view) {
    const int face = view.files.face_version;
    if (face != shown_face_) {
        face_.reset();  // before the new one is loaded, because both may be large
        shown_face_ = face;
        if (face != 0) face_.emplace(face_parent_, get_face_());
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

// The backlight alone cannot get dark enough for the night, see docs/display.md.
void Screen::update_shade(const View &view) {
    const int brightness = view.settings.brightness;
    if (brightness == shown_brightness_) return;  // a change draws the whole picture again
    shown_brightness_ = brightness;
    const int opacity = LV_OPA_COVER * (100 - brightness) * kDarkestShadePercent / (100 * 100);
    lv_obj_set_style_bg_opa(shade_, opacity, 0);
    lv_obj_set_hidden(shade_, brightness == 100);
}

}  // namespace netbell
