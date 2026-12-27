#pragma once

#include <string>
#include <vector>

#include "lvgl.h"

namespace netbell {

// Centred rows of text on a dark ground, readable above anything. An empty row takes no space, and one
// that is too wide ends in dots.
class TextRows {
public:
    TextRows(lv_obj_t *parent, int row_count, int width);

    lv_obj_t *widget() const { return column_; }  // to place all of them
    void set(int row, const std::string &text, lv_color_t color);

private:
    lv_obj_t *column_;
    std::vector<lv_obj_t *> rows_;
};

}  // namespace netbell
