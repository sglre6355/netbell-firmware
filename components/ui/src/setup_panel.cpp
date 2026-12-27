#include "setup_panel.h"

#include "fonts/fonts.h"

namespace netbell {
namespace {

lv_obj_t *make_line(lv_obj_t *parent, int y, int max_width) {
    lv_obj_t *line = lv_label_create(parent);
    lv_label_set_text(line, "");
    lv_obj_set_style_text_font(line, &font_ja_24, 0);
    lv_obj_set_style_max_width(line, max_width, 0);
    lv_label_set_long_mode(line, LV_LABEL_LONG_MODE_SCROLL_CIRCULAR);  // a long password has to be readable
    lv_obj_align(line, LV_ALIGN_TOP_MID, 0, y);
    return line;
}

void set_text(lv_obj_t *label, const std::string &text) {
    if (text != lv_label_get_text(label)) lv_label_set_text(label, text.c_str());
}

// 12345678901 is easier to type as 1234-567-8901.
std::string grouped(const std::string &digits) {
    if (digits.size() != 11) return digits;
    return digits.substr(0, 4) + "-" + digits.substr(4, 3) + "-" + digits.substr(7);
}

}  // namespace

SetupPanel::SetupPanel(lv_obj_t *parent) {
    lv_obj_t *ground = lv_obj_create(parent);
    lv_obj_remove_style_all(ground);
    lv_obj_set_size(ground, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_color(ground, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(ground, LV_OPA_COVER, 0);

    set_text(make_line(ground, 22, 200), "設定モード");

    qr_ = lv_qrcode_create(ground);
    lv_qrcode_set_size(qr_, 150);  // 6 pixels for each of the 25 modules
    lv_obj_set_style_border_color(qr_, lv_color_white(), 0);
    lv_obj_set_style_border_width(qr_, 18, 0);
    lv_obj_align(qr_, LV_ALIGN_TOP_MID, 0, 50);
    lv_obj_set_hidden(qr_, true);

    digits_ = make_line(ground, 240, 400);
    lv_obj_set_style_text_font(digits_, &font_digits_40, 0);

    name_ = make_line(ground, 288, 440);
    address_ = make_line(ground, 317, 420);
    password_ = make_line(ground, 346, 390);
}

void SetupPanel::update(const View &view) {
    if (view.pairing.qr != shown_qr_) {
        shown_qr_ = view.pairing.qr;
        lv_qrcode_update(qr_, shown_qr_.data(), shown_qr_.size());
        lv_obj_set_hidden(qr_, false);
    }
    set_text(digits_, grouped(view.pairing.digits));

    // Without Wi-Fi there is no LAN page.
    const bool online = view.wifi.connected;
    set_text(name_, online ? "http://netbell-" + view.settings.identifier + ".local" : "");
    set_text(address_, online ? "http://" + view.wifi.address : "");
    set_text(password_, online ? "パスワード " + view.settings.lan_password : "");
}

}  // namespace netbell
