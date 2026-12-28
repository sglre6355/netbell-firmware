#pragma once

#include <functional>
#include <memory>
#include <mutex>
#include <optional>

#include "core/core.h"
#include "files/face_file.h"
#include "lcd.h"

namespace netbell {

// The task that draws. Everything that uses LVGL runs in it.
class Display {
public:
    using GetFace = std::function<std::shared_ptr<const Face>()>;

    // The face is asked for in the task of the display, whenever it has changed.
    Display(Lcd &lcd, GetFace get_face);

    // Shows this from now on. Any task may call it, and it returns at once.
    void show(const View &view);

private:
    [[noreturn]] void run();
    std::optional<View> take_view();

    Lcd &lcd_;
    const GetFace get_face_;
    void *task_;

    std::mutex mutex_;  // for next_
    std::optional<View> next_;
};

}  // namespace netbell
