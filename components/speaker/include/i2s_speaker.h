#pragma once

#include <atomic>
#include <functional>
#include <memory>

#include "core/ports.h"
#include "files/file_store.h"

struct i2s_channel_obj_t;
struct QueueDefinition;

namespace netbell {

// The amplifier and its speaker, see "Audio" in docs/hardware.md. The pins carry the output only while
// a sound plays and are low in between, so that no noise reaches the amplifier.
class I2sSpeaker : public Speaker {
public:
    using GetFile = std::function<std::shared_ptr<const SoundFile>()>;

    // The file is asked for in the task of the speaker, whenever it is to be played.
    explicit I2sSpeaker(GetFile get_file);

    void play(Sound sound, int volume) override;
    void play_file(int volume) override;
    bool playing_file() const override { return playing_file_ != 0; }
    void stop() override;  // returns when it is silent, so that the motor can start

private:
    struct Request;

    void send(const Request &request);
    [[noreturn]] void run();
    void play_until_next_request(const std::function<bool(std::span<std::int16_t>)> &fill);

    const GetFile get_file_;
    std::atomic<int> playing_file_ = 0;  // the number of the request, or 0
    int last_file_ = 0;                  // only for the task of the core

    i2s_channel_obj_t *channel_;
    QueueDefinition *request_;  // holds one, and a newer one replaces it
    QueueDefinition *silent_;  // the speaker acknowledges each stop here
};

}  // namespace netbell
