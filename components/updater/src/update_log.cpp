#include "update_log.h"

namespace netbell {
namespace {

// Every version of the firmware has to understand what another one has stored, so do not change this.
const std::string kTrialKey = "trial";            // the path, a space and the version
const std::string kFailedKey = "failed";          // versions, each with a line break behind it
const std::string kLastResultKey = "last_result";
const std::string kWifi = "wifi";
const std::string kBle = "ble";

constexpr std::size_t kMaxFailedSize = 2000;  // NVS takes up to 4000 bytes, and a version has at most 31

bool on_list(const std::string &failed, const std::string &version) {
    return ("\n" + failed).contains("\n" + version + "\n");
}

}  // namespace

UpdateLog::UpdateLog(Storage &storage) : storage_(storage) {}

std::optional<UpdatePath> UpdateLog::start(bool on_trial, const std::string &running_version) {
    const std::string trial = storage_.load(kTrialKey).value_or("");
    const std::size_t space = trial.find(' ');
    if (on_trial) return trial.substr(0, space) == kBle ? UpdatePath::Ble : UpdatePath::Wifi;

    if (space != std::string::npos) {
        const std::string version = trial.substr(space + 1);
        if (version == running_version) {
            // Power was lost after confirming the image but before clearing its trial.
            pass_trial(version);
        } else {
            if (add_failure(version)) storage_.erase(kTrialKey);
            else pending_failure_ = version;  // keep the trial record for the next restart too
            set_last_result(version + "は正しく動かなかったため、元の版に戻しました");
        }
    }
    return std::nullopt;
}

bool UpdateLog::begin_trial(UpdatePath path, const std::string &version, const std::function<bool()> &select_image) {
    if (pending_failure_ && !add_failure(*pending_failure_)) return false;
    if (!storage_.save(kTrialKey, (path == UpdatePath::Ble ? kBle : kWifi) + " " + version)) return false;
    if (select_image()) return true;
    storage_.erase(kTrialKey);
    return false;
}

void UpdateLog::pass_trial(const std::string &running_version) {
    storage_.erase(kTrialKey);
    set_last_result(running_version + "に更新しました");
}

bool UpdateLog::has_failed(const std::string &version) const {
    return pending_failure_ == version || on_list(storage_.load(kFailedKey).value_or(""), version);
}

bool UpdateLog::add_failure(const std::string &version) {
    std::string failed = storage_.load(kFailedKey).value_or("");
    if (on_list(failed, version)) return true;
    failed += version + "\n";
    while (failed.size() > kMaxFailedSize) failed.erase(0, failed.find('\n') + 1);
    return storage_.save(kFailedKey, failed);
}

std::string UpdateLog::last_result() const { return storage_.load(kLastResultKey).value_or(""); }

void UpdateLog::set_last_result(const std::string &result) { storage_.save(kLastResultKey, result); }

}  // namespace netbell
