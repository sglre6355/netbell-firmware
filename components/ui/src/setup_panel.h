#pragma once

#include <string>

#include "core/core.h"
#include "lvgl.h"

namespace netbell {

// What setup mode shows instead of the face: the Matter pairing code, and address and password of the
// LAN page.
class SetupPanel {
public:
    explicit SetupPanel(lv_obj_t *parent);

    void update(const View &view);

private:
    lv_obj_t *qr_;
    lv_obj_t *digits_;
    lv_obj_t *name_;
    lv_obj_t *address_;
    lv_obj_t *password_;
    std::string shown_qr_;
};

}  // namespace netbell
