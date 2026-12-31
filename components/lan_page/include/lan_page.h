#pragma once

#include <esp_http_server.h>

#include <memory>
#include <string>

#include "core_task.h"
#include "files/file_store.h"

namespace netbell {

class HostName;

// The page for settings, alarms and status in the local network. It passes all requests on to the core.
class LanPage {
public:
    // The network stack must run, but Matter must not have started yet.
    LanPage(CoreTask &core, FileStore &files);
    ~LanPage();

    // Has to hear of every change. Returns at once.
    void update(const View &view);

private:
    struct Place {
        std::string name;
        std::string address;
        bool operator==(const Place &) const = default;
    };

    // In the task of the server
    esp_err_t send_page(httpd_req_t *request);
    esp_err_t log_in(httpd_req_t *request);
    esp_err_t log_out(httpd_req_t *request);
    esp_err_t carry_out(httpd_req_t *request);
    template <FileKind kKind>
    esp_err_t take_file(httpd_req_t *request);
    void renew_session();
    bool has_session(httpd_req_t *request) const;

    CoreTask &core_;
    FileStore &files_;
    httpd_handle_t server_;

    Place place_;  // the last one that update() has passed on

    // Only for the task of the server
    std::unique_ptr<HostName> host_name_;
    std::string password_;  // the one that the session belongs to
    std::string session_;   // a random number, in the cookie of every browser that has logged in
};

}  // namespace netbell
