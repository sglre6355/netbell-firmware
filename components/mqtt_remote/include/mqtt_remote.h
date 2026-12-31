#pragma once

#include <atomic>
#include <mutex>
#include <optional>
#include <string>

#include "core_task.h"

struct esp_mqtt_client;
struct esp_mqtt_event_t;

namespace netbell {

// Takes ring commands from an MQTT broker and publishes the state of the clock, docs/requirements.md.
class MqttRemote {
public:
    explicit MqttRemote(CoreTask &core);

    // Has to hear of every change. Returns at once.
    void update(const View &view);

private:
    struct Broker {
        std::string host;
        int port;
        std::string user;
        std::string password;
        std::string identifier;  // of the clock, for the topics
        bool operator==(const Broker &) const = default;
    };
    struct State {
        bool ringing;
        bool switch_on;
        bool operator==(const State &) const = default;
    };
    struct Input {
        std::optional<Broker> broker;
        State state = {};
        bool has_wifi = false;
        std::uint32_t wifi_session = 0;
    };

    // Connecting and disconnecting take time, so this has its own task.
    [[noreturn]] void run();
    Input take_input();
    void connect();
    void disconnect(bool say_goodbye);
    bool publish(const std::string &text);
    void report(MqttStatus status);

    // In the task of the client
    void on_event(int id, const esp_mqtt_event_t *event);
    void on_result(bool connected);

    CoreTask &core_;
    void *task_;

    std::mutex mutex_;  // for input_
    Input input_;

    std::atomic<bool> connected_ = false;
    std::atomic<bool> state_is_due_ = false;  // after every new connection
    std::atomic<bool> is_step_ = false;       // the user changed the broker and waits for the result

    // Only for the task
    esp_mqtt_client *client_ = nullptr;
    std::optional<Broker> broker_;
    std::uint32_t client_session_ = 0;  // fixed for the lifetime of a client
    std::string ring_topic_;
    std::string sound_topic_;
    std::string state_topic_;
    State published_ = {};
};

}  // namespace netbell
