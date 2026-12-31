#pragma once

#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

namespace netbell {

// The clock's side of Improv Wi-Fi over BLE, https://www.improv-wifi.com/ble/, without the BLE stack.
class Improv {
public:
    static constexpr std::uint8_t kCapabilities = 1 << 1;  // it answers a request for device information

    // What a client can read and gets told about
    enum class Value { State, Error, Result };

    struct Ports {
        std::function<void(Value)> notify;  // there is something new to read
        std::function<std::vector<std::string>()> device_info;  // firmware, version, chip and name
        // Moves Wi-Fi to this network. The answer is a call of connected().
        std::function<void(const std::string &ssid, const std::string &password, std::uint32_t attempt)> connect;
    };

    explicit Improv(Ports ports);

    // Any task may read. Everything else has to come from one task.
    std::string read(Value value) const;

    // Takes what a client wrote as a command. It may come in several pieces.
    void write(std::string_view piece);

    // The clock's new address, or an empty text if the network does not work.
    // False for a late answer to a superseded request.
    bool connected(std::uint32_t attempt, const std::string &address);

    // The client has left.
    void reset();

private:
    enum class State : std::uint8_t { Authorized = 2, Provisioning = 3, Provisioned = 4 };
    enum class Error : std::uint8_t { None = 0, InvalidPacket = 1, UnknownCommand = 2, UnableToConnect = 3 };
    enum class Command : std::uint8_t { WifiSettings = 1, DeviceInfo = 3 };

    void run(Command command, std::string_view data);
    void set(State state);
    void set(Error error);
    void answer(Command command, const std::vector<std::string> &texts);

    const Ports ports_;
    std::uint32_t attempt_ = 0;
    std::string packet_;  // as much of it as has arrived

    mutable std::mutex mutex_;  // for the rest
    State state_ = State::Authorized;
    Error error_ = Error::None;
    std::string result_;
};

}  // namespace netbell
