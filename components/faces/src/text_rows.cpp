#include "faces/text_rows.h"

#include <cstring>

#include "fonts/fonts.h"

namespace netbell {

TextRows::TextRows(lv_obj_t *parent, int row_count, int width) : column_(lv_obj_create(parent)) {
    lv_obj_remove_style_all(column_);
    lv_obj_set_size(column_, width, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(column_, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(column_, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    for (int i = 0; i < row_count; ++i) {
        lv_obj_t *row = lv_label_create(column_);
        lv_label_set_text(row, "");
        lv_label_set_long_mode(row, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_style_max_width(row, width, 0);
        lv_obj_set_style_max_height(row, lv_font_get_line_height(&font_ja_24) + 4, 0);
        lv_obj_set_style_text_font(row, &font_ja_24, 0);
        lv_obj_set_style_bg_color(row, lv_color_black(), 0);
        lv_obj_set_style_bg_opa(row, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(row, 8, 0);
        lv_obj_set_style_pad_hor(row, 8, 0);
        lv_obj_set_style_pad_ver(row, 2, 0);
        lv_obj_set_hidden(row, true);
        rows_.push_back(row);
    }
}

void TextRows::set(int index, const std::string &text, lv_color_t color) {
    lv_obj_t *row = rows_[index];
    lv_obj_set_hidden(row, text.empty());
    if (!lv_color_eq(lv_obj_get_style_text_color(row, LV_PART_MAIN), color)) lv_obj_set_style_text_color(row, color, 0);
    if (text != lv_label_get_text(row)) lv_label_set_text(row, text.c_str());
}

}  // namespace netbell
