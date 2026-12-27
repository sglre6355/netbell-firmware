#include "matter_node.h"

#include <app/server/CommissioningWindowManager.h>
#include <app/server/Server.h>
#include <esp_check.h>
#include <esp_matter.h>
#include <esp_matter_providers.h>
#include <esp_wifi.h>
#include <platform/ESP32/BLEManagerImpl.h>
#include <platform/ESP32/NetworkCommissioningDriver.h>
#include <setup_payload/ManualSetupPayloadGenerator.h>
#include <setup_payload/OnboardingCodesUtil.h>
#include <setup_payload/QRCodeSetupPayloadGenerator.h>

#include <atomic>
#include <cstdint>
#include <cstring>
#include <string>

#include "bell_sound.h"
#include "pairing_code.h"

namespace netbell {
namespace {

using chip::DeviceLayer::ChipDeviceEvent;

PairingCodes read_codes() {
    constexpr chip::RendezvousInformationFlags kOverBle(chip::RendezvousInformationFlag::kBLE);
    char qr[chip::QRCodeBasicSetupPayloadGenerator::kMaxQRCodeBase38RepresentationLength + 1];
    char digits[chip::kManualSetupLongCodeCharLength + 1];
    chip::MutableCharSpan qr_span(qr);
    chip::MutableCharSpan digits_span(digits);
    ESP_ERROR_CHECK(GetQRCode(qr_span, kOverBle) == CHIP_NO_ERROR ? ESP_OK : ESP_FAIL);
    ESP_ERROR_CHECK(GetManualPairingCode(digits_span, kOverBle) == CHIP_NO_ERROR ? ESP_OK : ESP_FAIL);
    return {{qr_span.data(), qr_span.size()}, {digits_span.data(), digits_span.size()}};
}

wifi_sta_config_t stored_network() {
    wifi_config_t config = {};
    ESP_ERROR_CHECK_WITHOUT_ABORT(esp_wifi_get_config(WIFI_IF_STA, &config));
    return config.sta;
}

template <std::size_t kSize>
chip::ByteSpan text_span(const std::uint8_t (&text)[kSize]) {
    return {text, strnlen(reinterpret_cast<const char *>(text), kSize)};
}

}  // namespace

class MatterNode::Impl {
public:
    Impl(CoreTask &core, Storage &storage, std::vector<ble_gatt_svc_def> services)
        : core_(core), pairing_code_(storage), bell_(core) {
        esp_matter::set_custom_commissionable_data_provider(&pairing_code_);

        esp_matter::node::config_t node_config;
        esp_matter::node_t *node = esp_matter::node::create(&node_config, nullptr, nullptr);
        esp_matter::endpoint::chime::config_t chime_config;
        chime_config.chime.delegate = &bell_;
        esp_matter::endpoint::chime::create(node, &chime_config, esp_matter::ENDPOINT_FLAG_NONE, nullptr);

        SuccessOrDie(chip::DeviceLayer::Internal::BLEMgrImpl().ConfigureExtraServices(services, true));
        ESP_ERROR_CHECK(esp_matter::start(
            [](const ChipDeviceEvent *event, intptr_t self) { reinterpret_cast<Impl *>(self)->on_event(*event); },
            reinterpret_cast<intptr_t>(this)));

        core_.post([codes = read_codes()](Core &core) { core.report(codes); });
        SuccessOrDie(chip::DeviceLayer::SystemLayer().ScheduleLambda([this] {
            network_ = stored_network();
            check_pairing_window();
        }));
    }

    void update(const View &view) { setup_mode_ = view.setup_mode; }

private:
    // --- The rest runs in Matter's task ---

    void on_event(const ChipDeviceEvent &event) {
        namespace EventType = chip::DeviceLayer::DeviceEventType;
        switch (event.Type) {
            case EventType::kCommissioningSessionStarted:
                core_.post([](Core &core) { core.report_activity(); });
                break;
            case EventType::kCommissioningComplete:
                core_.post([](Core &core) { core.report_step(true); });
                break;
            case EventType::kFailSafeTimerExpired:  // pairing took too long or was given up
                core_.post([](Core &core) { core.report_step(false); });
                break;
            case EventType::kInterfaceIpAddressChanged: take_over_network(); break;
            default: break;
        }
    }

    // Every second, because Matter closes the window by itself in many cases: after 15 minutes, after a
    // pairing, and after too many failures. A window that a paired controller has opened is left alone
    // outside setup mode. It does not use BLE.
    void check_pairing_window() {
        auto &window = chip::Server::GetInstance().GetCommissioningWindowManager();
        const bool is_open = window.IsCommissioningWindowOpen();
        const bool is_ours = is_open && window.CommissioningWindowStatusForCluster() ==
                                            chip::app::Clusters::AdministratorCommissioning::
                                                CommissioningWindowStatusEnum::kWindowNotOpen;
        if (setup_mode_ && !is_ours) {
            window.CloseCommissioningWindow();
            LogErrorOnFailure(window.OpenBasicCommissioningWindow(window.MaxCommissioningTimeout()));
        }
        if (!setup_mode_ && is_ours) {
            window.ExpireFailSafeIfHeldByOpenPASESession();
            window.CloseCommissioningWindow();
        }
        LogErrorOnFailure(chip::DeviceLayer::SystemLayer().StartTimer(
            chip::System::Clock::Seconds16(1),
            [](chip::System::Layer *, void *self) { static_cast<Impl *>(self)->check_pairing_window(); }, this));
    }

    // Matter reads the network from the Wi-Fi driver only when it starts. If Improv has changed it since,
    // a pairing that fails would bring back the old one. So this passes the new one on.
    void take_over_network() {
        const wifi_sta_config_t network = stored_network();
        const bool is_known = std::memcmp(network.ssid, network_.ssid, sizeof network.ssid) == 0 &&
                              std::memcmp(network.password, network_.password, sizeof network.password) == 0;
        if (is_known || chip::Server::GetInstance().GetFailSafeContext().IsFailSafeArmed()) return;

        auto &driver = chip::DeviceLayer::NetworkCommissioning::ESPWiFiDriver::GetInstance();
        chip::MutableCharSpan no_text;
        std::uint8_t index;
        chip::DeviceLayer::NetworkCommissioning::Network old_network;
        auto *networks = driver.GetNetworks();
        if (networks->Next(old_network)) {
            driver.RemoveNetwork({old_network.networkID, old_network.networkIDLen}, no_text, index);
        }
        networks->Release();
        driver.AddOrUpdateNetwork(text_span(network.ssid), text_span(network.password), no_text, index);
        LogErrorOnFailure(driver.CommitConfiguration());
        network_ = network;
    }

    CoreTask &core_;
    PairingCode pairing_code_;
    BellSound bell_;
    std::atomic<bool> setup_mode_ = false;
    wifi_sta_config_t network_ = {};  // the one that Matter knows
};

MatterNode::MatterNode(CoreTask &core, Storage &storage, const std::vector<ble_gatt_svc_def> &services)
    : impl_(std::make_unique<Impl>(core, storage, services)) {}

MatterNode::~MatterNode() = default;

void MatterNode::update(const View &view) { impl_->update(view); }

}  // namespace netbell
