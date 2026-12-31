#include "wifi.h"

#include <doctest/doctest.h>
#include <esp_event.h>
#include <esp_netif.h>
#include <esp_timer.h>
#include <esp_wifi.h>

#include <cstring>
#include <vector>

namespace netbell {
namespace {

struct Station {
    Station() {
        fake::now_us = 0;
        fake::network = {};
        fake::access_point.reset();
        std::memcpy(fake::network.sta.ssid, "saved", 5);
    }

    void connect(const std::string &ssid) {
        wifi.connect(ssid, "", [this, ssid](const auto &address) { results.push_back(ssid + "=" + address); });
    }

    std::string configured() const {
        const auto *text = reinterpret_cast<const char *>(fake::network.sta.ssid);
        return {text, strnlen(text, sizeof fake::network.sta.ssid)};
    }

    void lose(const std::string &ssid, int reason = 1) {
        wifi_event_sta_disconnected_t event = {};
        REQUIRE(ssid.size() <= sizeof event.ssid);
        ssid.copy(reinterpret_cast<char *>(event.ssid), ssid.size());
        event.ssid_len = ssid.size();
        event.reason = reason;
        fake::emit(WIFI_EVENT_STA_DISCONNECTED, &event);
    }

    void got_ip(const std::string &ssid) {
        if (!ssid.empty()) {
            wifi_ap_record_t ap = {};
            ssid.copy(reinterpret_cast<char *>(ap.ssid), sizeof ap.ssid);
            fake::access_point = ap;
        }
        ip_event_got_ip_t event = {};
        event.ip_info.ip.text = "192.0.2.1";
        fake::emit(IP_EVENT_STA_GOT_IP, &event);
    }

    WifiStatus status;
    std::vector<std::string> results;
    Wifi wifi{[this](const WifiStatus &change) { status = change; }};
    esp_timer &timer = fake::timers.at("wifi_attempt");
};

TEST_CASE_FIXTURE(Station, "a queued timeout cannot cancel a replacement Wi-Fi attempt") {
    connect("first");
    REQUIRE(timer.delay == 30'000'000);
    fake::now_us = 29'999'999;
    connect("second");
    ++fake::now_us;
    timer.fire();
    CHECK(results.empty());
    CHECK(configured() == "second");
    CHECK(timer.delay == 30'000'000);
    fake::now_us += 29'999'999;
    timer.fire();
    CHECK(results == std::vector<std::string>{"second="});
    CHECK(configured() == "saved");
    CHECK(timer.delay == 0);
}

TEST_CASE_FIXTURE(Station, "old Wi-Fi events cannot report failure or success on the new network") {
    connect("kitchen");
    for (int i = 0; i < 3; ++i) {
        lose("saved");
        lose("kit");
        lose("kitchen", WIFI_REASON_ASSOC_LEAVE);
    }
    CHECK(results.empty());
    CHECK(configured() == "kitchen");
    got_ip("");  // no access point
    CHECK_FALSE(status.connected);
    got_ip("saved");
    CHECK_FALSE(status.connected);
    CHECK(results.empty());
    got_ip("kitchen");
    CHECK(status.connected);
    CHECK(results == std::vector<std::string>{"kitchen=192.0.2.1"});
    CHECK(timer.delay == 0);
    fake::now_us = 40'000'000;
    timer.fire();
    CHECK(configured() == "kitchen");
    CHECK(results.size() == 1);
}

TEST_CASE_FIXTURE(Station, "three failures restore the saved network even with a full-length SSID") {
    const std::string name(32, 'a');
    connect(name);
    lose(name);
    lose(name);
    CHECK(configured() == name);
    CHECK(results.empty());
    lose(name);
    CHECK(configured() == "saved");
    CHECK(results == std::vector<std::string>{name + "="});
}

TEST_CASE_FIXTURE(Station, "a failed timeout timer leaves the working network configured") {
    timer.fail_start = true;
    connect("another");
    CHECK(results == std::vector<std::string>{"another="});
    CHECK(configured() == "saved");
}

}  // namespace
}  // namespace netbell
