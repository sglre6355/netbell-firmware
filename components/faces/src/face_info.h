#pragma once

#include "faces/clock_face.h"
#include "faces/text_rows.h"

namespace netbell {

std::string date_text(const std::tm &time);  // 12月31日(木)
std::string time_text(const std::tm &time);  // 7:05

// What every face shows besides the time: the end of a snooze or that the switch is off, and the next
// alarm.
class FaceInfo {
public:
    FaceInfo(lv_obj_t *parent, int width);

    lv_obj_t *widget() const { return rows_.widget(); }
    void update(const FaceData &data);

private:
    TextRows rows_;
};

// Every face instantiates this at the end of its source file, for the table in faces.cpp.
template <class Face>
std::unique_ptr<ClockFace> make_face() {
    return std::make_unique<Face>();
}

}  // namespace netbell
