#include "update_log.h"

#include <string>

#include "../core/simulation.h"

namespace netbell {
namespace {

// The storage outlives a restart, the log does not.
struct Clock {
    std::optional<UpdatePath> restart(bool on_trial) {
        log = std::make_unique<UpdateLog>(storage);
        return log->start(on_trial);
    }
    FakeStorage storage;
    std::unique_ptr<UpdateLog> log = std::make_unique<UpdateLog>(storage);
};

TEST_CASE_FIXTURE(Clock, "without an update there is nothing to tell") {
    CHECK(!restart(false));
    CHECK(log->last_result() == "");
    CHECK(!log->has_failed("1.0"));
    CHECK(!log->has_failed(""));
}

TEST_CASE_FIXTURE(Clock, "a new image learns how it arrived, and passes its trial") {
    for (const UpdatePath path : {UpdatePath::Wifi, UpdatePath::Ble}) {
        log->add_trial(path, "2.0");
        CHECK(restart(true) == path);
        log->pass_trial("2.0");
        CHECK(log->last_result() == "2.0に更新しました");

        CHECK(!restart(false));
        CHECK(log->last_result() == "2.0に更新しました");
        CHECK(!log->has_failed("2.0"));
    }
}

TEST_CASE_FIXTURE(Clock, "an image that did not pass its trial has failed") {
    log->add_trial(UpdatePath::Wifi, "2.0-3-gabcdef0");
    SUBCASE("it ran for a while") { CHECK(restart(true) == UpdatePath::Wifi); }
    SUBCASE("it did not even start") {}
    CHECK(!restart(false));
    CHECK(log->has_failed("2.0-3-gabcdef0"));
    CHECK(log->last_result() == "2.0-3-gabcdef0は正しく動かなかったため、元の版に戻しました");

    for (const char *other : {"2.0", "2.0-3", "3-gabcdef0", "2.0-3-gabcdef0-dirty"}) {
        CHECK(!log->has_failed(other));
    }
}

TEST_CASE_FIXTURE(Clock, "a failed version stays on the list after further restarts and failures") {
    for (const char *version : {"2.0", "3.0"}) {
        log->add_trial(UpdatePath::Ble, version);
        restart(false);
        restart(false);
    }
    CHECK(log->has_failed("2.0"));
    CHECK(log->has_failed("3.0"));
}

TEST_CASE_FIXTURE(Clock, "a user may install a failed version again over BLE, and it may work then") {
    log->add_trial(UpdatePath::Wifi, "2.0");
    restart(false);
    log->add_trial(UpdatePath::Ble, "2.0");
    CHECK(restart(true) == UpdatePath::Ble);
    log->pass_trial("2.0");
    CHECK(log->last_result() == "2.0に更新しました");
}

TEST_CASE_FIXTURE(Clock, "the list of failed versions forgets the oldest ones before it gets too long") {
    const std::string long_version(28, 'x');
    for (int i = 100; i < 300; ++i) {
        log->add_trial(UpdatePath::Wifi, long_version + std::to_string(i));
        restart(false);
    }
    CHECK(!log->has_failed(long_version + "100"));
    CHECK(log->has_failed(long_version + "299"));
    CHECK(log->has_failed(long_version + "250"));
    for (const auto &[key, value] : storage.values) CHECK(value.size() < 4000);
}

}  // namespace
}  // namespace netbell
