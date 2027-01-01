#pragma once

#include <functional>
#include <memory>
#include <optional>

#include "core/core.h"
#include "faces/clock_face.h"
#include "faces/text_rows.h"
#include "setup_panel.h"

namespace netbell {

// The whole picture: the selected face, and above it everything that faces do not know of. It uses
// nothing but LVGL, so it also runs on a PC.
class Screen {
public:
    using GetFace = std::function<std::shared_ptr<const Face>()>;

    Screen(lv_obj_t *parent, GetFace get_face);

    void update(const View &view);

private:
    void update_face(const View &view);
    void update_notices(const View &view);
    void update_hint(const View &view);
    void update_shade(const View &view);

    const GetFace get_face_;

    // From the back to the front
    lv_obj_t *face_parent_;
    lv_obj_t *setup_parent_;
    TextRows notices_;
    lv_obj_t *hint_;
    lv_obj_t *shade_;  // black and partly transparent, makes the picture darker

    int shown_face_ = 0;  // its version, or 0 for none
    int shown_brightness_ = 100;
    std::optional<ClockFace> face_;
    std::optional<SetupPanel> setup_panel_;  // only in setup mode
};

}  // namespace netbell
