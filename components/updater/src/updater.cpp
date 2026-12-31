#include "updater.h"

#include <esp_app_desc.h>
#include <esp_check.h>
#include <esp_log.h>
#include <esp_ota_ops.h>
#include <esp_system.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

#include <cstdint>
#include <utility>

#include "remote_image.h"
#include "update_log.h"

namespace netbell {
namespace {

const char *const TAG = "updater";

constexpr int kStackSize = 8 * 1024;
constexpr int kPriority = 3;

constexpr std::int64_t kSecond = 1'000'000;  // of esp_timer
constexpr std::int64_t kTrial = 5 * 60 * kSecond;
constexpr std::int64_t kDay = 24 * 60 * 60 * kSecond;
constexpr std::int64_t kRetry = 60 * 60 * kSecond;

const std::string kDamaged = "受け取ったファームウェアは使えません";
const std::string kAlreadyRunning = "このバージョンのファームウェアはすでに動作しています";
const std::string kInterrupted = "ファームウェアの受信が途中で切れました";

std::string running_version() { return esp_app_get_description()->version; }

bool is_on_trial() {
    esp_ota_img_states_t state;
    return esp_ota_get_state_partition(esp_ota_get_running_partition(), &state) == ESP_OK &&
           state == ESP_OTA_IMG_PENDING_VERIFY;
}

TaskHandle_t start_task(const char *name, TaskFunction_t function, void *updater) {
    TaskHandle_t task;
    const bool started = xTaskCreate(function, name, kStackSize, updater, kPriority, &task) == pdPASS;
    ESP_ERROR_CHECK(started ? ESP_OK : ESP_ERR_NO_MEM);
    return task;
}

}  // namespace

struct Updater::IncomingImage {
    const esp_partition_t *slot;
    std::size_t size;
    std::size_t received = 0;
    esp_ota_handle_t handle = 0;
    bool installed = false;
    bool same_version = false;
    StaticSemaphore_t storage{};
    SemaphoreHandle_t checked = xSemaphoreCreateBinaryStatic(&storage);

    ~IncomingImage() { vSemaphoreDelete(checked); }
};

Updater::Updater(CoreTask &core, Storage &storage)
    : core_(core),
      log_(std::make_unique<UpdateLog>(storage)),
      trial_(log_->start(is_on_trial(), running_version())),
      slot_is_taken_(trial_.has_value()) {
    status_.last_result = log_->last_result();
    report_progress(std::nullopt);

    if (trial_) {
        esp_timer_create_args_t args = {};
        args.name = "trial";
        args.callback = [](void *self) { static_cast<Updater *>(self)->limit_trial(); };
        args.arg = this;
        ESP_ERROR_CHECK(esp_timer_create(&args, &trial_timer_));
        ESP_ERROR_CHECK(esp_timer_start_periodic(trial_timer_, kSecond));
    }
    task_ = start_task("updater", [](void *self) { static_cast<Updater *>(self)->run(); }, this);
}

Updater::~Updater() = default;

bool Updater::needs_setup_service() const { return trial_ == UpdatePath::Ble; }

void Updater::setup_service_started() {
    setup_service_started_ = true;
    wake_task();
}

void Updater::update(const View &view) {
    {
        const std::lock_guard lock(mutex_);
        if (source_.url != view.settings.update_url) {
            source_.url = view.settings.update_url;
            ++source_.revision;
        } else if (has_wifi_ == view.wifi.connected) {
            return;
        }
        has_wifi_ = view.wifi.connected;
    }
    wake_task();
}

Updater::Source Updater::source_if_online() {
    const std::lock_guard lock(mutex_);
    return has_wifi_ ? source_ : Source{};
}

bool Updater::still_current(const Source &source) {
    const std::lock_guard lock(mutex_);
    return source.revision == source_.revision;
}

void Updater::wake_task() { xTaskNotifyGive(static_cast<TaskHandle_t>(task_)); }

void Updater::wait(int seconds) { ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(seconds * 1000)); }

void Updater::run() {
    if (trial_) try_out_running_image();

    std::uint32_t last_revision = 0;
    std::int64_t next_look = 0;
    while (true) {
        const Source source = source_if_online();
        if (!source.url.empty() && (source.revision != last_revision || esp_timer_get_time() >= next_look)) {
            const bool answered = look_for_update(source);
            last_revision = source.revision;
            next_look = esp_timer_get_time() + (answered ? kDay : kRetry);
        }
        wait(60);
    }
}

// --- The trial of a new image ---

void Updater::try_out_running_image() {
    while (!has_proof()) wait(10);
    if (esp_timer_get_time() >= kTrial) vTaskSuspend(nullptr);  // too late, see below

    ESP_ERROR_CHECK(esp_timer_stop(trial_timer_));
    ESP_ERROR_CHECK(esp_ota_mark_app_valid_cancel_rollback());
    log_->pass_trial(running_version());
    report_result(log_->last_result());
    slot_is_taken_ = false;
}

bool Updater::has_proof() {
    if (trial_ == UpdatePath::Ble) return setup_service_started_;
    const Source source = source_if_online();
    return !source.url.empty() && RemoteImage(source.url).version() && still_current(source);
}

// Every second during a trial. The updater's own task could not do this, because it may be waiting for a
// server that never answers. After a restart, the bootloader goes back to the old image by itself.
void Updater::limit_trial() {
    if (esp_timer_get_time() < kTrial) return;
    core_.post([this](Core &core) {
        if (is_on_trial() && core.may_restart(trial_ == UpdatePath::Wifi)) esp_restart();
    });
}

// --- Automatic updates ---

bool Updater::look_for_update(const Source &source) {
    RemoteImage image(source.url);
    const auto version = image.version();
    if (!version || !still_current(source)) return false;
    if (*version == running_version() || log_->has_failed(*version)) return true;
    if (slot_is_taken_.exchange(true)) return false;
    install(image, *version, source);
    slot_is_taken_ = false;
    return true;
}

// Returns only if it does not work.
void Updater::install(RemoteImage &image, const std::string &version, const Source &source) {
    ESP_LOGI(TAG, "installing %s", version.c_str());
    while (still_current(source)) {
        report_progress(image.percent());
        if (!image.load()) break;
    }
    const auto *slot = image.finish();
    if (!still_current(source)) return report_result("更新用アドレスの変更により更新を中止しました");
    if (!slot || !log_->begin_trial(UpdatePath::Wifi, version,
                                    [slot] { return esp_ota_set_boot_partition(slot) == ESP_OK; })) {
        return report_result(version + "をインストールできませんでした");
    }
    restart_when_allowed(true);
}

// --- An image that comes in pieces ---

bool Updater::start_image(std::size_t size) {
    drop_image();
    if (slot_is_taken_.exchange(true)) return false;
    image_ = std::make_unique<IncomingImage>(esp_ota_get_next_update_partition(nullptr), size);
    if (!image_->slot || size == 0 || size > image_->slot->size ||
        esp_ota_begin(image_->slot, OTA_WITH_SEQUENTIAL_WRITES, &image_->handle) != ESP_OK) {
        discard_image(kDamaged);
        return false;
    }
    report_progress(0);
    return true;
}

bool Updater::add_to_image(std::string_view piece) {
    if (!image_) return false;
    if (piece.empty() || piece.size() > image_->size - image_->received ||
        esp_ota_write(image_->handle, piece.data(), piece.size()) != ESP_OK) {
        esp_ota_abort(image_->handle);
        discard_image(kDamaged);
        return false;
    }
    image_->received += piece.size();
    report_progress(static_cast<int>(100ULL * image_->received / image_->size));
    if (image_->received < image_->size) return true;

    // Checking the signature takes more stack than the caller may have.
    start_task("install", [](void *self) { static_cast<Updater *>(self)->install_incoming_image(); }, this);
    xSemaphoreTake(image_->checked, portMAX_DELAY);
    const bool installed = image_->installed;
    if (installed) {
        image_.reset();
    } else {
        discard_image(image_->same_version ? kAlreadyRunning : kDamaged);
    }
    return installed;
}

void Updater::drop_image() {
    if (!image_) return;
    esp_ota_abort(image_->handle);
    discard_image(kInterrupted);
}

void Updater::discard_image(const std::string &reason) {
    image_.reset();
    report_result(reason);
    report_step(false);
    slot_is_taken_ = false;
}

void Updater::install_incoming_image() {
    esp_app_desc_t description;
    const bool verified = esp_ota_end(image_->handle) == ESP_OK &&
                          esp_ota_get_partition_description(image_->slot, &description) == ESP_OK;
    const auto version = verified ? image_version(description.version) : std::nullopt;
    image_->same_version = version && *version == running_version();
    const bool installed = version && !image_->same_version && log_->begin_trial(
        UpdatePath::Ble, *version, [this] { return esp_ota_set_boot_partition(image_->slot) == ESP_OK; });
    if (installed) report_step(true);
    image_->installed = installed;
    xSemaphoreGive(image_->checked);  // from here on, the image may be gone
    if (!installed) vTaskDelete(nullptr);

    vTaskDelay(pdMS_TO_TICKS(2000));  // the answer still has to reach the sender
    restart_when_allowed(false);
}

// --- Common ---

void Updater::restart_when_allowed(bool automatic) {
    while (true) {
        // In the core's task, so that nothing can begin to ring in between
        core_.run([&](Core &core) {
            if (core.may_restart(automatic)) esp_restart();
        });
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}

void Updater::report_progress(std::optional<int> percent) {
    if (percent && percent == status_.progress) return;
    status_.progress = percent;
    core_.post([status = status_](Core &core) { core.report(status); });
}

void Updater::report_result(const std::string &result) {
    log_->set_last_result(result);
    status_.last_result = result;
    report_progress(std::nullopt);
}

void Updater::report_step(bool success) {
    core_.post([success](Core &core) { core.report_step(success); });
}

}  // namespace netbell
