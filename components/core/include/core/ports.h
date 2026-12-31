#pragma once

#include <cstdint>
#include <optional>
#include <string>

// What the core needs from the hardware and from ESP-IDF. The tests replace all of it.
namespace netbell {

using Millis = std::int64_t;   // since the firmware started
using Seconds = std::int64_t;  // since 1970, UTC

class Clock {
public:
    virtual ~Clock() = default;
    virtual Millis uptime() const = 0;  // never jumps
    virtual std::optional<Seconds> utc() const = 0;  // empty while the time is unknown
};

class Motor {
public:
    virtual ~Motor() = default;
    virtual void start(int strength) = 0;  // 0 to 100 %, and 0 % still rings
    virtual void stop() = 0;
};

enum class Sound { SetupStarted, Success, Failure };

class Speaker {
public:
    virtual ~Speaker() = default;
    virtual void play(Sound sound, int volume) = 0;  // 0 to 100 %, returns at once
    virtual void play_file(int volume) = 0;          // the uploaded sound, once
    virtual bool playing_file() const = 0;
    virtual void stop() = 0;
};

class Storage {
public:
    virtual ~Storage() = default;
    virtual std::optional<std::string> load(const std::string &key) = 0;
    virtual bool save(const std::string &key, const std::string &value) = 0;
    virtual bool erase(const std::string &key) = 0;
};

// The files for the face and the sound, docs/clock-faces.md
class Files {
public:
    virtual ~Files() = default;
    virtual bool reset_face() = 0;  // returns at once, and false if a file is being uploaded
};

class System {
public:
    virtual ~System() = default;
    virtual void factory_reset() = 0;  // erases everything and restarts
};

}  // namespace netbell
