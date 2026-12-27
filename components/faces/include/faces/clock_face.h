#pragma once

#include <ctime>
#include <memory>
#include <optional>
#include <span>
#include <string>

#include "lvgl.h"

// How faces work and how to add one is described in docs/clock-faces.md.
namespace netbell {

struct NextAlarm {
    std::tm when;
    std::string name;
};

struct FaceData {
    std::tm now;  // local time
    std::optional<NextAlarm> next_alarm;
    std::optional<std::tm> snooze_until;
    bool ringing;
    bool switch_on;
};

class ClockFace {
public:
    virtual ~ClockFace() = default;                 // frees timers and styles, not the widgets
    virtual void create(lv_obj_t *parent) = 0;      // builds the widgets once
    virtual void update(const FaceData &data) = 0;  // every second and on any change
};

struct FaceEntry {
    const char *id;    // saved in the settings, never changes
    const char *name;  // shown to the user
    std::unique_ptr<ClockFace> (*make)();
};

std::span<const FaceEntry> faces();

}  // namespace netbell
