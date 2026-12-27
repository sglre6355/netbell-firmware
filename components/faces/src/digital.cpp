#include "face_info.h"
#include "fonts/fonts.h"

namespace netbell {

// Large digits, with weekday and date
class DigitalFace : public ClockFace {
public:
    void create(lv_obj_t *parent) override {
        const lv_color_t light = lv_color_hex(0xF5F0E1);
        time_ = make_label(parent, &font_digits_120, light);
        lv_obj_align(time_, LV_ALIGN_CENTER, 0, 0);
        date_ = make_label(parent, &font_ja_24, light);
        lv_obj_align(date_, LV_ALIGN_CENTER, 0, 72);
        info_.emplace(parent, 340);
        lv_obj_align(info_->widget(), LV_ALIGN_TOP_MID, 0, 334);
    }

    void update(const FaceData &data) override {
        set_text(time_, time_text(data.now));
        set_text(date_, date_text(data.now));
        info_->update(data);
    }

private:
    static lv_obj_t *make_label(lv_obj_t *parent, const lv_font_t *font, lv_color_t color) {
        lv_obj_t *label = lv_label_create(parent);
        lv_obj_set_style_text_font(label, font, 0);
        lv_obj_set_style_text_color(label, color, 0);
        return label;
    }

    static void set_text(lv_obj_t *label, const std::string &text) {
        if (text != lv_label_get_text(label)) lv_label_set_text(label, text.c_str());
    }

    lv_obj_t *time_;
    lv_obj_t *date_;
    std::optional<FaceInfo> info_;
};

template std::unique_ptr<ClockFace> make_face<DigitalFace>();

}  // namespace netbell
