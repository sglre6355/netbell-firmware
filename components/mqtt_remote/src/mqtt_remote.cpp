#include "mqtt_remote.h"

#include <esp_check.h>
#include <esp_crt_bundle.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <mqtt_client.h>

#include <cstdint>
#include <string_view>
#include <utility>

namespace netbell {
namespace {

constexpr int kPriority = 4;
constexpr int kStackSize = 6 * 1024;

constexpr int kKeepAliveSeconds = 30;

const std::string kOffline = R"({"online": false})";

std::string online(bool ringing, bool switch_on) {
    const auto to_text = [](bool value) { return value ? "true" : "false"; };
    return std::string(R"({"online": true, "ringing": )") + to_text(ringing) + R"(, "switch": )" + to_text(switch_on) +
           "}";
}

}  // namespace

MqttRemote::MqttRemote(CoreTask &core) : core_(core) {
    TaskHandle_t task;
    const TaskFunction_t entry = [](void *self) { static_cast<MqttRemote *>(self)->run(); };
    const bool started = xTaskCreate(entry, "mqtt_remote", kStackSize, this, kPriority, &task) == pdPASS;
    ESP_ERROR_CHECK(started ? ESP_OK : ESP_ERR_NO_MEM);
    task_ = task;
}

void MqttRemote::update(const View &view) {
    const Settings &settings = view.settings;
    {
        const std::lock_guard lock(mutex_);
        input_.broker.reset();
        if (!settings.mqtt_host.empty()) {
            input_.broker = {settings.mqtt_host, settings.mqtt_port, settings.mqtt_user, settings.mqtt_password,
                             settings.identifier};
        }
        input_.state = {view.ringing, view.switch_on};
        input_.has_wifi = view.wifi.connected;
        input_.wifi_session = view.wifi_session;
    }
    xTaskNotifyGive(static_cast<TaskHandle_t>(task_));
}

MqttRemote::Input MqttRemote::take_input() {
    const std::lock_guard lock(mutex_);
    return input_;
}

void MqttRemote::run() {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    broker_ = take_input().broker;  // the stored one, so nobody waits for its result
    while (true) {
        const Input input = take_input();

        // A connection must not survive a loss of Wi-Fi, or it could deliver an old command afterwards.
        const bool same_session = client_session_ == input.wifi_session;
        if (client_ && (!same_session || input.broker != broker_)) disconnect(same_session);
        if (input.broker != broker_) {
            broker_ = input.broker;
            is_step_ = broker_.has_value();
        }
        if (!client_ && broker_ && input.has_wifi) {
            client_session_ = input.wifi_session;
            connect();
        }

        if (connected_ && (state_is_due_.exchange(false) || input.state != published_)) {
            if (publish(online(input.state.ringing, input.state.switch_on))) published_ = input.state;
            else state_is_due_ = true;  // retry with the latest state on the next update
        }
        report(!broker_ ? MqttStatus::Off : connected_ ? MqttStatus::Connected : MqttStatus::Connecting);
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    }
}

void MqttRemote::connect() {
    ring_topic_ = "netbell/" + broker_->identifier + "/ring";
    sound_topic_ = "netbell/" + broker_->identifier + "/sound";
    state_topic_ = "netbell/" + broker_->identifier + "/state";

    esp_mqtt_client_config_t config = {};  // with a clean session, which is the default
    config.broker.address.transport = MQTT_TRANSPORT_OVER_SSL;
    config.broker.address.hostname = broker_->host.c_str();
    config.broker.address.port = broker_->port;
    config.broker.verification.crt_bundle_attach = esp_crt_bundle_attach;
    if (!broker_->user.empty()) {
        config.credentials.username = broker_->user.c_str();
        config.credentials.authentication.password = broker_->password.c_str();
    }
    config.session.keepalive = kKeepAliveSeconds;
    config.session.last_will.topic = state_topic_.c_str();
    config.session.last_will.msg = kOffline.c_str();
    config.session.last_will.qos = 1;
    config.session.last_will.retain = true;

    client_ = esp_mqtt_client_init(&config);
    ESP_ERROR_CHECK(client_ ? ESP_OK : ESP_ERR_NO_MEM);
    const esp_event_handler_t handler = [](void *self, esp_event_base_t, std::int32_t id, void *event) {
        static_cast<MqttRemote *>(self)->on_event(id, static_cast<esp_mqtt_event_handle_t>(event));
    };
    ESP_ERROR_CHECK(esp_mqtt_client_register_event(client_, MQTT_EVENT_ANY, handler, this));
    ESP_ERROR_CHECK(esp_mqtt_client_start(client_));
}

void MqttRemote::disconnect(bool say_goodbye) {
    // After a clean end, the broker does not send the last will.
    if (connected_ && say_goodbye) publish(kOffline);
    ESP_ERROR_CHECK_WITHOUT_ABORT(esp_mqtt_client_destroy(client_));
    client_ = nullptr;
    connected_ = false;
}

// Without a delivery guarantee (QoS 0), because a repeated old state could replace a newer one. A new
// connection starts with the current state anyway.
bool MqttRemote::publish(const std::string &text) {
    const auto size = static_cast<int>(text.size());
    return esp_mqtt_client_publish(client_, state_topic_.c_str(), text.c_str(), size, 0, true) >= 0;
}

void MqttRemote::report(MqttStatus status) {
    core_.post([status](Core &core) { core.report(status); });
}

void MqttRemote::on_event(int id, const esp_mqtt_event_t *event) {
    switch (id) {
        case MQTT_EVENT_CONNECTED:
            // Also without a guarantee, because that could ring the bell twice for one command.
            esp_mqtt_client_subscribe_single(event->client, ring_topic_.c_str(), 0);
            esp_mqtt_client_subscribe_single(event->client, sound_topic_.c_str(), 0);
            state_is_due_ = true;
            on_result(true);
            break;
        case MQTT_EVENT_DISCONNECTED: on_result(false); break;
        case MQTT_EVENT_DATA: {
            if (event->retain || event->data_len <= 0 || event->data_len != event->total_data_len ||
                !event->topic || event->topic_len <= 0) return;
            const std::string_view topic(event->topic, event->topic_len);
            if (topic != ring_topic_ && topic != sound_topic_) return;
            core_.post([session = client_session_, is_sound = topic == sound_topic_,
                        command = std::string(event->data, event->data_len)](Core &core) {
                // The Wi-Fi event may already be queued ahead of us, even while this client is alive.
                if (session != core.wifi_session()) return;
                is_sound ? core.sound_command(command) : core.ring_command(command);
            });
            break;
        }
        default: break;
    }
}

void MqttRemote::on_result(bool connected) {
    connected_ = connected;
    if (is_step_.exchange(false)) {
        core_.post([connected](Core &core) { core.report_step(connected); });
    }
    xTaskNotifyGive(static_cast<TaskHandle_t>(task_));
}

}  // namespace netbell
