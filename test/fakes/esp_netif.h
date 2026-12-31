#pragma once

struct esp_ip4_addr_t {
    const char *text;
};
struct ip_event_got_ip_t {
    struct {
        esp_ip4_addr_t ip;
    } ip_info;
};
inline const char *esp_ip4addr_ntoa(const esp_ip4_addr_t *address, char *, int) { return address->text; }
