#include "face_info.h"
#include "fonts/fonts.h"

namespace netbell {

// Hands for hours, minutes and seconds on a classic dial
class AnalogFace : public ClockFace {
public:
    void create(lv_obj_t *parent) override {
        dial_ = lv_scale_create(parent);
        lv_obj_remove_style_all(dial_);
        lv_obj_set_size(dial_, 472, 472);
        lv_obj_center(dial_);
        lv_scale_set_mode(dial_, LV_SCALE_MODE_ROUND_INNER);
        lv_scale_set_angle_range(dial_, 360);
        lv_scale_set_rotation(dial_, 270);  // starts at the top
        lv_scale_set_range(dial_, 0, kFullTurn);
        lv_scale_set_total_tick_count(dial_, 60 + 1);
        lv_scale_set_major_tick_every(dial_, 5);
        static const char *kNumerals[] = {"12", "1", "2", "3", "4", "5", "6", "7", "8", "9", "10", "11", nullptr};
        lv_scale_set_text_src(dial_, kNumerals);

        const lv_color_t light = lv_color_hex(0xF5F0E1);
        lv_obj_set_style_text_font(dial_, &font_digits_40, LV_PART_INDICATOR);
        lv_obj_set_style_text_color(dial_, light, LV_PART_INDICATOR);
        lv_obj_set_style_line_color(dial_, light, LV_PART_INDICATOR);
        lv_obj_set_style_line_width(dial_, 5, LV_PART_INDICATOR);
        lv_obj_set_style_length(dial_, 18, LV_PART_INDICATOR);
        lv_obj_set_style_pad_radial(dial_, 14, LV_PART_INDICATOR);  // between the ticks and the numerals
        lv_obj_set_style_line_color(dial_, lv_color_hex(0x9E9A8E), LV_PART_ITEMS);
        lv_obj_set_style_line_width(dial_, 2, LV_PART_ITEMS);
        lv_obj_set_style_length(dial_, 10, LV_PART_ITEMS);

        hours_ = make_hand(12, light);
        minutes_ = make_hand(8, light);
        seconds_ = make_hand(3, lv_color_hex(0xFF7043));

        lv_obj_t *cap = lv_obj_create(dial_);
        lv_obj_remove_style_all(cap);
        lv_obj_set_size(cap, 20, 20);
        lv_obj_center(cap);
        lv_obj_set_style_radius(cap, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(cap, lv_color_hex(0xFF7043), 0);
        lv_obj_set_style_bg_opa(cap, LV_OPA_COVER, 0);

        info_.emplace(parent, 272);
        lv_obj_align(info_->widget(), LV_ALIGN_TOP_MID, 0, 280);
    }

    void update(const FaceData &data) override {
        const int second = data.now.tm_sec;
        const int minute = data.now.tm_min * 60 + second;
        const int hour = data.now.tm_hour % 12 * 3600 + minute;
        lv_scale_set_line_needle_value(dial_, hours_, 100, hour);
        lv_scale_set_line_needle_value(dial_, minutes_, 150, minute * 12);
        lv_scale_set_line_needle_value(dial_, seconds_, 200, second * 60 * 12);
        info_->update(data);
    }

private:
    static constexpr int kFullTurn = 12 * 3600;  // of the hour hand, in seconds

    lv_obj_t *make_hand(int width, lv_color_t color) {
        lv_obj_t *hand = lv_line_create(dial_);
        lv_obj_set_style_line_width(hand, width, 0);
        lv_obj_set_style_line_color(hand, color, 0);
        lv_obj_set_style_line_rounded(hand, true, 0);
        return hand;
    }

    lv_obj_t *dial_;
    lv_obj_t *hours_;
    lv_obj_t *minutes_;
    lv_obj_t *seconds_;
    std::optional<FaceInfo> info_;
};

template std::unique_ptr<ClockFace> make_face<AnalogFace>();

}  // namespace netbell
