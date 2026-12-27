#include "host_name.h"

#include <esp_check.h>
#include <esp_mac.h>
#include <esp_netif_ip_addr.h>
#include <mdns.h>

#include <cstdint>
#include <cstdio>

namespace netbell {

HostName::HostName() {
    ESP_ERROR_CHECK(mdns_init());
    // Without a main name, mDNS answers no question at all, and Matter sets one only when it has
    // something to announce. Until then this one stands in, in the form that Matter uses.
    std::uint8_t mac[6];
    ESP_ERROR_CHECK(esp_read_mac(mac, ESP_MAC_WIFI_STA));
    char main_name[13];
    std::snprintf(main_name, sizeof main_name, "%02X%02X%02X%02X%02X%02X", mac[0], mac[1], mac[2], mac[3], mac[4],
                  mac[5]);
    ESP_ERROR_CHECK(mdns_hostname_set(main_name));
}

void HostName::set(const std::string &name, const std::string &address) {
    mdns_ip_addr_t entry = {};
    entry.addr.type = ESP_IPADDR_TYPE_V4;
    if (esp_netif_str_to_ip4(address.c_str(), &entry.addr.u_addr.ip4) != ESP_OK) return;

    if (name == name_) {
        ESP_ERROR_CHECK_WITHOUT_ABORT(mdns_delegate_hostname_set_address(name.c_str(), &entry));
        return;
    }
    if (!name_.empty()) ESP_ERROR_CHECK_WITHOUT_ABORT(mdns_delegate_hostname_remove(name_.c_str()));
    ESP_ERROR_CHECK_WITHOUT_ABORT(mdns_delegate_hostname_add(name.c_str(), &entry));
    name_ = name;
}

}  // namespace netbell
