#pragma once

#include "io_expander.h"

namespace netbell {

// The button and the slide switch, not debounced
class Inputs {
public:
    explicit Inputs(IoExpander &expander);

    bool button_down();
    bool switch_on() const;

private:
    IoExpander &expander_;
};

}  // namespace netbell
