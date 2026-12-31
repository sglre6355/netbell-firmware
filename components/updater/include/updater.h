#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>

#include "core_task.h"

struct esp_timer;

namespace netbell {

class RemoteImage;
class UpdateLog;
enum class UpdatePath;

// Installs new firmware, and goes back to the old one if the new one does not prove that it can take the
// next update, docs/requirements.md. Once a day it looks for a new version at the update address.
class Updater {
public:
    // The storage has to survive a factory reset.
    Updater(CoreTask &core, Storage &storage);
    ~Updater();

    // True if the running image came over BLE and has to start the setup service to prove itself.
    bool needs_setup_service() const;
    void setup_service_started();

    // Has to hear of every change. Returns at once.
    void update(const View &view);

    // An image that comes in pieces. All calls have to come from one task. The last piece returns after
    // the image has been checked and installed. False means that the image is refused.
    bool start_image(std::size_t size);
    bool add_to_image(std::string_view piece);
    void drop_image();  // if it is not complete

private:
    struct IncomingImage;
    struct Source {
        std::string url;
        std::uint32_t revision = 0;  // also changes if the same URL is disabled and enabled again
    };

    // Waiting for a server takes time, so this has its own task.
    [[noreturn]] void run();
    void try_out_running_image();
    bool has_proof();
    void limit_trial();
    bool look_for_update(const Source &source);  // false if there is no answer
    void install(RemoteImage &image, const std::string &version, const Source &source);
    void install_incoming_image();
    [[noreturn]] void restart_when_allowed(bool automatic);

    void wake_task();
    void wait(int seconds);  // or until someone wakes the task
    Source source_if_online();
    bool still_current(const Source &source);

    void discard_image(const std::string &reason);
    void report_progress(std::optional<int> percent);
    void report_result(const std::string &result);
    void report_step(bool success);

    CoreTask &core_;
    const std::unique_ptr<UpdateLog> log_;
    void *task_;

    const std::optional<UpdatePath> trial_;  // of the running image
    esp_timer *trial_timer_ = nullptr;
    std::atomic<bool> setup_service_started_ = false;

    // The flash has room for one new image. Only whoever has taken the slot may use the next two.
    std::atomic<bool> slot_is_taken_;
    UpdateStatus status_;
    std::unique_ptr<IncomingImage> image_;

    std::mutex mutex_;  // for the rest
    Source source_;
    bool has_wifi_ = false;
};

}  // namespace netbell
