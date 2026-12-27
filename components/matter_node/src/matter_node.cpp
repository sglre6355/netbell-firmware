#include "matter_node.h"

#include <esp_check.h>
#include <esp_matter.h>
#include <esp_matter_providers.h>
#include <platform/ESP32/BLEManagerImpl.h>

#include "pairing_code.h"

namespace netbell {

class MatterNode::Impl {
public:
    Impl(Storage &storage, std::vector<ble_gatt_svc_def> services) : pairing_code_(storage) {
        esp_matter::set_custom_commissionable_data_provider(&pairing_code_);

        esp_matter::node::config_t node_config;
        esp_matter::node::create(&node_config, nullptr, nullptr);

        SuccessOrDie(chip::DeviceLayer::Internal::BLEMgrImpl().ConfigureExtraServices(services, true));
        ESP_ERROR_CHECK(esp_matter::start(nullptr));
    }

private:
    PairingCode pairing_code_;
};

MatterNode::MatterNode(Storage &storage, const std::vector<ble_gatt_svc_def> &services)
    : impl_(std::make_unique<Impl>(storage, services)) {}

MatterNode::~MatterNode() = default;

}  // namespace netbell
