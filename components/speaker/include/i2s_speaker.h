#pragma once

#include "core/ports.h"

struct i2s_channel_obj_t;
struct QueueDefinition;

namespace netbell {

// The amplifier and its speaker, docs/hardware.md. The output never stops: without a sound it sends
// silence.
class I2sSpeaker : public Speaker {
public:
    I2sSpeaker();

    void play(Sound sound, int volume) override;
    void stop() override;  // returns when it is silent, so that the motor can start

private:
    [[noreturn]] void run();

    i2s_channel_obj_t *channel_;
    QueueDefinition *request_;  // holds one, and a newer one replaces it
};

}  // namespace netbell
