#pragma once

#include <array>
#include <cstdint>

#include "io_expander.h"

struct esp_lcd_panel_t;

namespace netbell {

// The round LCD, docs/display.md. It starts black, with the backlight on.
class Lcd {
public:
    static constexpr int kSize = 480;  // pixels in each direction

    // Afterwards, GPIO2 is free for the bell motor.
    explicit Lcd(IoExpander &expander);

    // Two pictures of kSize x kSize pixels in RGB565. One is shown while the other one can be drawn.
    const std::array<std::uint16_t *, 2> &frames() const { return frames_; }

    // Shows this picture and returns once the other one is no longer in use.
    void show(const std::uint16_t *frame);

    void set_brightness(int percent);  // of the backlight, 0 to 100 %, and 0 % is still on

private:
    esp_lcd_panel_t *panel_ = nullptr;
    std::array<std::uint16_t *, 2> frames_{};
    void *frame_sent_;  // semaphore
};

}  // namespace netbell
