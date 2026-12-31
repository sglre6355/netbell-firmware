#include "improv.h"

#include <doctest/doctest.h>

#include <numeric>
#include <string>
#include <utility>
#include <vector>

namespace netbell {
namespace {

using Value = Improv::Value;

std::string text(const std::string &content) { return static_cast<char>(content.size()) + content; }

std::string packet(int command, const std::string &data) {
    const std::string content = static_cast<char>(command) + text(data);
    return content + std::accumulate(content.begin(), content.end(), '\0');
}

// What a client sees: the values that were announced, and what it then read
struct Client {
    using Notification = std::pair<Value, std::string>;

    std::vector<Notification> news() { return std::exchange(notifications, {}); }

    std::vector<Notification> notifications;
    std::vector<std::pair<std::string, std::string>> networks;
    std::uint32_t current = 0;
    Improv improv{{
        .notify = [this](Value value) { notifications.emplace_back(value, improv.read(value)); },
        .device_info = [] { return std::vector<std::string>{"netbell", "1.0", "ESP32-S3", "netbell-c0de"}; },
        .connect = [this](const std::string &ssid, const std::string &password, std::uint32_t attempt) {
            current = attempt;
            networks.emplace_back(ssid, password);
        },
    }};
};

const std::string kAuthorized = "\x02";
const std::string kProvisioning = "\x03";
const std::string kProvisioned = "\x04";
const std::string kNoError(1, '\0');
const std::string kInvalidPacket = "\x01";
const std::string kUnknownCommand = "\x02";
const std::string kUnableToConnect = "\x03";

const std::string kWifiSettings = packet(1, text("MyWirelessAP") + text("mysecurepassword"));

TEST_CASE_FIXTURE(Client, "a new client reads that it may send Wi-Fi settings") {
    CHECK(improv.read(Value::State) == kAuthorized);
    CHECK(improv.read(Value::Error) == kNoError);
    CHECK(improv.read(Value::Result).empty());
}

TEST_CASE_FIXTURE(Client, "Wi-Fi settings lead to a connection and to the address of the LAN page") {
    CHECK(kWifiSettings.substr(0, 3) == "\x01\x1E\x0C");  // the example of the standard
    improv.write(kWifiSettings);
    CHECK(networks == std::vector<std::pair<std::string, std::string>>{{"MyWirelessAP", "mysecurepassword"}});
    CHECK(news() == std::vector<Notification>{{Value::Error, kNoError}, {Value::State, kProvisioning}});

    improv.connected(current, "192.168.0.7");
    CHECK(news() == std::vector<Notification>{{Value::State, kProvisioned},
                                              {Value::Result, packet(1, text("http://192.168.0.7"))}});
}

TEST_CASE_FIXTURE(Client, "after a failed connection, a client can try again") {
    improv.write(kWifiSettings);
    news();
    improv.connected(current, "");
    CHECK(news() == std::vector<Notification>{{Value::State, kAuthorized}, {Value::Error, kUnableToConnect}});

    improv.write(packet(1, text("open network") + text("")));
    CHECK(networks.back() == std::pair<std::string, std::string>{"open network", ""});
    CHECK(news() == std::vector<Notification>{{Value::Error, kNoError}, {Value::State, kProvisioning}});
}

TEST_CASE_FIXTURE(Client, "the clock tells what it is") {
    improv.write(std::string("\x03\x00\x03", 3));
    CHECK(news() == std::vector<Notification>{
                        {Value::Error, kNoError},
                        {Value::Result, packet(3, text("netbell") + text("1.0") + text("ESP32-S3") +
                                                      text("netbell-c0de"))}});
}

TEST_CASE_FIXTURE(Client, "a command may arrive in pieces of any size") {
    for (const char c : kWifiSettings) improv.write({&c, 1});
    CHECK(networks.size() == 1);
    improv.write(kWifiSettings.substr(0, 20));
    CHECK(networks.size() == 1);
    improv.write(kWifiSettings.substr(20));
    CHECK(networks.size() == 2);
}

TEST_CASE_FIXTURE(Client, "a damaged command does nothing, and the next one works") {
    std::vector<std::string> damaged = {
        kWifiSettings.substr(0, kWifiSettings.size() - 1) + "x",  // checksum
        kWifiSettings + "x",                                       // too long
        packet(1, ""),
        packet(1, text("only a name")),
        packet(1, text(std::string("a\0b", 3)) + text("password")),
        packet(1, text("name") + text(std::string("pass\0word", 9))),
        packet(1, text("") + text("password")),
        packet(1, text("name") + "\x20too short"),
        packet(1, text("name") + text("password") + "x"),
        packet(1, text(std::string(33, 'x')) + text("password")),
        packet(1, text("name") + text(std::string(65, 'x'))),
    };
    for (const std::string &command : damaged) {
        CAPTURE(command);
        improv.write(command);
        CHECK(news().back() == Notification{Value::Error, kInvalidPacket});
        CHECK(networks.empty());
    }
    improv.write(kWifiSettings);
    CHECK(networks.size() == 1);
}

TEST_CASE_FIXTURE(Client, "commands that the clock does not offer are refused") {
    for (const int command : {0, 2, 4, 5, 6, 255}) {
        improv.write(packet(command, ""));
        CHECK(news().back() == Notification{Value::Error, kUnknownCommand});
    }
}

TEST_CASE_FIXTURE(Client, "a late connection result cannot finish a newer Wi-Fi request") {
    improv.write(kWifiSettings);
    const auto old = current;
    SUBCASE("the same client retries") {}
    SUBCASE("a different client arrives") { improv.reset(); }
    improv.write(packet(1, text("other") + text("")));
    news();
    CHECK_FALSE(improv.connected(old, "192.168.0.7"));
    CHECK_FALSE(improv.connected(old, ""));
    CHECK(news().empty());
    CHECK(improv.read(Value::State) == kProvisioning);
    CHECK(improv.connected(current, "192.168.1.8"));
    CHECK(improv.read(Value::Result) == packet(1, text("http://192.168.1.8")));
    improv.write(kWifiSettings);
    CHECK(improv.read(Value::Result).empty());
}

TEST_CASE_FIXTURE(Client, "the next client starts afresh") {
    improv.write(kWifiSettings);
    improv.write(kWifiSettings.substr(0, 5));
    improv.reset();
    news();
    improv.connected(current, "192.168.0.7");  // meant for the one before
    CHECK(news().empty());
    CHECK(improv.read(Value::State) == kAuthorized);

    improv.write(kWifiSettings);
    CHECK(networks.size() == 2);
}

}  // namespace
}  // namespace netbell
