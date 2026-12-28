#pragma once

#include <string>

#include "faces/clock_face.h"
#include "faces/text_rows.h"

namespace netbell {

std::string date_text(const std::tm &time);  // such as 12月28日(月)
std::string time_text(const std::tm &time);  // such as 7:05

// The notes on a face: the end of a snooze or that the switch is off, and the next alarm with its name
class FaceInfo {
public:
    FaceInfo(lv_obj_t *parent, int width);

    lv_obj_t *widget() const { return rows_.widget(); }  // to place it
    void update(const FaceData &data);

private:
    TextRows rows_;
};

}  // namespace netbell
