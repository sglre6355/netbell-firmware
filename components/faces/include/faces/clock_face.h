#pragma once

#include <ctime>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "files/face_file.h"
#include "lvgl.h"

namespace netbell {

struct NextAlarm {
    std::tm when;
    std::string name;
};

struct FaceData {
    std::optional<std::tm> now;  // local time. While it is unknown, a face hides everything that shows it.
    std::optional<NextAlarm> next_alarm;
    std::optional<std::tm> snooze_until;
    bool switch_on;
};

// Draws the face that a file describes, docs/clock-faces.md.
class ClockFace {
public:
    class Layer;

    // Everything it draws is on top of the parent and lasts as long as this object.
    ClockFace(lv_obj_t *parent, std::shared_ptr<const Face> face);
    ~ClockFace();

    void update(const FaceData &data);  // every second and on any change

private:
    const std::shared_ptr<const Face> face_;
    lv_obj_t *const ground_;
    std::vector<std::unique_ptr<Layer>> layers_;
};

}  // namespace netbell
