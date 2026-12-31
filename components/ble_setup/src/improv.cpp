#include "improv.h"

#include <numeric>
#include <optional>
#include <utility>

namespace netbell {
namespace {

// A packet is a command, the length of its data, the data, and a checksum.
constexpr std::size_t kPacketOverhead = 3;

constexpr std::size_t kMaxSsid = 32;
constexpr std::size_t kMaxPassword = 64;

std::uint8_t checksum(std::string_view bytes) {
    return std::accumulate(bytes.begin(), bytes.end(), std::uint8_t{0});
}

std::uint8_t byte_at(std::string_view bytes, std::size_t index) { return static_cast<std::uint8_t>(bytes[index]); }

// Texts come one after the other, each behind its length. Takes the first one off.
std::optional<std::string> take_text(std::string_view &data) {
    if (data.empty() || data.size() - 1 < byte_at(data, 0)) return std::nullopt;
    const std::string text(data.substr(1, byte_at(data, 0)));
    data.remove_prefix(1 + text.size());
    return text;
}

}  // namespace

Improv::Improv(Ports ports) : ports_(std::move(ports)) {}

std::string Improv::read(Value value) const {
    const std::lock_guard lock(mutex_);
    switch (value) {
        case Value::State: return {static_cast<char>(state_)};
        case Value::Error: return {static_cast<char>(error_)};
        default: return result_;
    }
}

void Improv::write(std::string_view piece) {
    packet_ += piece;
    if (packet_.size() < kPacketOverhead) return;
    const std::size_t size = kPacketOverhead + byte_at(packet_, 1);
    if (packet_.size() < size) return;

    const std::string packet = std::exchange(packet_, {});
    const std::string_view content = std::string_view(packet).substr(0, size - 1);
    if (packet.size() > size || byte_at(packet, size - 1) != checksum(content)) return set(Error::InvalidPacket);
    run(static_cast<Command>(content[0]), content.substr(2));
}

void Improv::run(Command command, std::string_view data) {
    set(Error::None);
    switch (command) {
        case Command::WifiSettings: {
            const auto ssid = take_text(data);
            const auto password = take_text(data);
            const bool valid = ssid && password && data.empty() && !ssid->empty() && ssid->size() <= kMaxSsid &&
                               password->size() <= kMaxPassword && !ssid->contains('\0') && !password->contains('\0');
            if (!valid) return set(Error::InvalidPacket);
            set(State::Provisioning);
            return ports_.connect(*ssid, *password, ++attempt_);
        }
        case Command::DeviceInfo: return answer(command, ports_.device_info());
        default: return set(Error::UnknownCommand);
    }
}

bool Improv::connected(std::uint32_t attempt, const std::string &address) {
    if (attempt != attempt_ || read(Value::State)[0] != static_cast<char>(State::Provisioning)) return false;
    if (address.empty()) {
        set(State::Authorized);
        set(Error::UnableToConnect);
    } else {
        set(State::Provisioned);
        answer(Command::WifiSettings, {"http://" + address});
    }
    return true;
}

void Improv::reset() {
    packet_.clear();
    const std::lock_guard lock(mutex_);
    state_ = State::Authorized;
    error_ = Error::None;
    result_.clear();
}

void Improv::set(State state) {
    {
        const std::lock_guard lock(mutex_);
        state_ = state;
        if (state == State::Provisioning) result_.clear();
    }
    ports_.notify(Value::State);
}

void Improv::set(Error error) {
    {
        const std::lock_guard lock(mutex_);
        error_ = error;
    }
    ports_.notify(Value::Error);
}

void Improv::answer(Command command, const std::vector<std::string> &texts) {
    std::string data;
    for (const std::string &text : texts) data += static_cast<char>(text.size()) + text;

    std::string packet{static_cast<char>(command), static_cast<char>(data.size())};
    packet += data;
    packet += static_cast<char>(checksum(packet));
    {
        const std::lock_guard lock(mutex_);
        result_ = std::move(packet);
    }
    ports_.notify(Value::Result);
}

}  // namespace netbell
