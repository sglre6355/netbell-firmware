#pragma once

#include <mutex>
#include <optional>

#include "core/core.h"
#include "lcd.h"

namespace netbell {

// The task that draws. Everything that uses LVGL runs in it.
class Display {
public:
    explicit Display(Lcd &lcd);

    // Shows this from now on. Any task may call it, and it returns at once.
    void show(const View &view);

private:
    [[noreturn]] void run();
    std::optional<View> take_view();

    Lcd &lcd_;
    void *task_;

    std::mutex mutex_;  // for next_
    std::optional<View> next_;
};

}  // namespace netbell
