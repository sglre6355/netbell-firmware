#include "lan_page.h"

#include <esp_check.h>
#include <esp_random.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <vector>

#include "api.h"
#include "host_name.h"

extern const char kPage[] asm("_binary_page_html_start");

namespace netbell {
namespace {

constexpr int kStackSize = 6 * 1024;
constexpr int kMaxSockets = 5;
constexpr std::size_t kMaxBodySize = 8 * 1024;
constexpr std::size_t kPieceSize = 4 * 1024;  // of a file
constexpr int kWrongPasswordDelayMs = 1000;  // slows down guessing

std::string random_number() {
    std::array<std::uint32_t, 4> number;
    esp_fill_random(number.data(), sizeof number);
    std::string text;
    for (const std::uint32_t part : number) text += std::to_string(part);
    return text;
}

// Treat an oversized body as an empty (invalid) request. A prefix might itself be a valid command.
std::optional<std::string> read_body(httpd_req_t *request) {
    if (request->content_len > kMaxBodySize) return std::string{};
    std::string body(request->content_len, '\0');
    for (std::size_t received = 0; received < body.size();) {
        const int count = httpd_req_recv(request, body.data() + received, body.size() - received);
        if (count <= 0) return std::nullopt;
        received += count;
    }
    return body;
}

// Passes the body on piece by piece. Returns why it was refused, or nullptr. Empty if the connection broke off.
std::optional<const char *> receive_file(httpd_req_t *request, FileStore &files, FileKind kind) {
    auto upload = files.start_upload(kind, request->content_len);
    if (!upload) return upload.error();
    std::vector<char> piece(kPieceSize);
    for (std::size_t left = request->content_len; left > 0;) {
        const int count = httpd_req_recv(request, piece.data(), std::min(left, piece.size()));
        if (count <= 0) return std::nullopt;
        left -= count;
        if (const auto result = (*upload)->add({piece.data(), static_cast<std::size_t>(count)}); !result) {
            return result.error();
        }
    }
    return nullptr;
}

esp_err_t send_status(httpd_req_t *request, const char *status) {
    httpd_resp_set_status(request, status);
    return httpd_resp_send(request, nullptr, 0);
}

template <esp_err_t (LanPage::*handle)(httpd_req_t *)>
void add_path(httpd_handle_t server, httpd_method_t method, const char *path, LanPage *page) {
    httpd_uri_t uri = {};
    uri.uri = path;
    uri.method = method;
    uri.handler = [](httpd_req_t *request) { return (static_cast<LanPage *>(request->user_ctx)->*handle)(request); };
    uri.user_ctx = page;
    ESP_ERROR_CHECK(httpd_register_uri_handler(server, &uri));
}

}  // namespace

LanPage::LanPage(CoreTask &core, FileStore &files)
    : core_(core), files_(files), host_name_(std::make_unique<HostName>()) {
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.stack_size = kStackSize;
    config.max_open_sockets = kMaxSockets;
    config.lru_purge_enable = true;  // browsers keep connections open that they no longer use
    ESP_ERROR_CHECK(httpd_start(&server_, &config));
    add_path<&LanPage::send_page>(server_, HTTP_GET, "/", this);
    add_path<&LanPage::log_in>(server_, HTTP_POST, "/login", this);
    add_path<&LanPage::log_out>(server_, HTTP_POST, "/logout", this);
    add_path<&LanPage::carry_out>(server_, HTTP_POST, "/api", this);
    add_path<&LanPage::take_file<FileKind::Face>>(server_, HTTP_POST, "/face", this);
    add_path<&LanPage::take_file<FileKind::Sound>>(server_, HTTP_POST, "/sound", this);
}

LanPage::~LanPage() = default;

void LanPage::update(const View &view) {
    const Place place = {"netbell-" + view.settings.identifier, view.wifi.address};
    if (place == place_) return;

    // mDNS makes its callers wait, so the server's task calls it.
    struct Change {
        HostName &host_name;
        Place place;
    };
    auto change = std::make_unique<Change>(*host_name_, place);
    const auto apply = [](void *arg) {
        const std::unique_ptr<Change> change(static_cast<Change *>(arg));
        change->host_name.set(change->place.name, change->place.address);
    };
    if (httpd_queue_work(server_, apply, change.get()) != ESP_OK) return;  // the next call tries again
    change.release();
    place_ = place;
}

esp_err_t LanPage::send_page(httpd_req_t *request) {
    httpd_resp_set_hdr(request, "Cache-Control", "no-cache");
    return httpd_resp_sendstr(request, kPage);
}

// The body is the password.
esp_err_t LanPage::log_in(httpd_req_t *request) {
    const auto password = read_body(request);
    if (!password) return ESP_FAIL;
    renew_session();
    if (*password != password_) {
        vTaskDelay(pdMS_TO_TICKS(kWrongPasswordDelayMs));
        return send_status(request, "403 Forbidden");
    }
    const std::string cookie = "session=" + session_ + "; Path=/; HttpOnly; SameSite=Strict";
    httpd_resp_set_hdr(request, "Set-Cookie", cookie.c_str());
    return send_status(request, HTTPD_204);
}

// The cookie is shared by tabs at this address. Other browsers keep their own login.
esp_err_t LanPage::log_out(httpd_req_t *request) {
    httpd_resp_set_hdr(request, "Set-Cookie", "session=; Path=/; Max-Age=0; HttpOnly; SameSite=Strict");
    return send_status(request, HTTPD_204);
}

esp_err_t LanPage::carry_out(httpd_req_t *request) {
    const auto body = read_body(request);
    if (!body) return ESP_FAIL;
    renew_session();
    if (!has_session(request)) return send_status(request, "401 Unauthorized");
    httpd_resp_set_hdr(request, "Cache-Control", "no-store");
    const std::string result = core_.ask([&](Core &core) { return answer(core, *body); });
    httpd_resp_set_type(request, "application/json");
    return httpd_resp_send(request, result.data(), static_cast<ssize_t>(result.size()));
}

template <FileKind kKind>
esp_err_t LanPage::take_file(httpd_req_t *request) {
    renew_session();
    if (!has_session(request)) return send_status(request, "401 Unauthorized");
    const auto refusal = receive_file(request, files_, kKind);
    if (!refusal) return ESP_FAIL;
    core_.post([](Core &core) { core.report_activity(); });
    httpd_resp_set_type(request, "application/json");
    if (!*refusal) return httpd_resp_sendstr(request, R"({"ok":true})");
    return httpd_resp_sendstr(request, (R"({"ok":false,"error":")" + std::string(*refusal) + R"("})").c_str());
}

// A new password ends all sessions.
void LanPage::renew_session() {
    const std::string password = core_.ask([](Core &core) { return core.settings().lan_password; });
    if (password == password_) return;
    password_ = password;
    session_ = random_number();
}

bool LanPage::has_session(httpd_req_t *request) const {
    std::array<char, 48> value;
    std::size_t size = value.size();
    return httpd_req_get_cookie_val(request, "session", value.data(), &size) == ESP_OK && value.data() == session_;
}

}  // namespace netbell
