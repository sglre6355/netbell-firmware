#include "update_log.h"

#include <string>

#include "../core/simulation.h"

namespace netbell {
namespace {

// The storage outlives a restart, the log does not.
struct Clock {
    void install(UpdatePath path, const std::string &version) {
        REQUIRE(log->begin_trial(path, version, [] { return true; }));
    }
    std::optional<UpdatePath> restart(bool on_trial, const std::string &running = "1.0") {
        log = std::make_unique<UpdateLog>(storage);
        return log->start(on_trial, running);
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
        install(path, "2.0");
        CHECK(restart(true) == path);
        log->pass_trial("2.0");
        CHECK(log->last_result() == "2.0に更新しました");

        CHECK(!restart(false));
        CHECK(log->last_result() == "2.0に更新しました");
        CHECK(!log->has_failed("2.0"));
    }
}

TEST_CASE_FIXTURE(Clock, "the boot partition changes only after recording the trial") {
    bool selected = false;
    const auto select = [&] {
        CHECK(storage.values.at("trial") == "ble 2.0");
        selected = true;
        return true;
    };
    storage.works = false;
    CHECK_FALSE(log->begin_trial(UpdatePath::Ble, "2.0", select));
    CHECK_FALSE(selected);
    storage.works = true;
    CHECK(log->begin_trial(UpdatePath::Ble, "2.0", select));
    CHECK(selected);
    CHECK(restart(true, "2.0") == UpdatePath::Ble);
}

TEST_CASE_FIXTURE(Clock, "a refused boot partition cancels the trial") {
    CHECK_FALSE(log->begin_trial(UpdatePath::Wifi, "2.0", [] { return false; }));
    CHECK_FALSE(storage.values.contains("trial"));
    CHECK_FALSE(restart(false));
    CHECK_FALSE(log->has_failed("2.0"));
}

TEST_CASE_FIXTURE(Clock, "a power cut after confirmation keeps the accepted image off the failure list") {
    install(UpdatePath::Wifi, "2.0");
    CHECK(restart(true, "2.0") == UpdatePath::Wifi);
    CHECK_FALSE(restart(false, "2.0"));
    CHECK_FALSE(log->has_failed("2.0"));
    CHECK_FALSE(storage.values.contains("trial"));
    CHECK(log->last_result() == "2.0に更新しました");
}

TEST_CASE_FIXTURE(Clock, "a storage outage during rollback cannot forget a failed image") {
    install(UpdatePath::Wifi, "2.0");
    storage.works = false;
    CHECK_FALSE(restart(false));
    CHECK(log->has_failed("2.0"));
    CHECK(storage.values.contains("trial"));
    CHECK_FALSE(log->begin_trial(UpdatePath::Ble, "3.0", [] { return true; }));
    storage.works = true;
    SUBCASE("another restart saves the failure") {
        CHECK_FALSE(restart(false));
        CHECK_FALSE(storage.values.contains("trial"));
    }
    SUBCASE("the next update saves the failure before replacing its trial record") {
        install(UpdatePath::Ble, "3.0");
        CHECK(restart(true, "3.0") == UpdatePath::Ble);
    }
    CHECK(log->has_failed("2.0"));
    CHECK_FALSE(log->has_failed("3.0"));
}

TEST_CASE_FIXTURE(Clock, "an image that did not pass its trial has failed") {
    install(UpdatePath::Wifi, "2.0-3-gabcdef0");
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
        install(UpdatePath::Ble, version);
        restart(false);
        restart(false);
    }
    CHECK(log->has_failed("2.0"));
    CHECK(log->has_failed("3.0"));
}

TEST_CASE_FIXTURE(Clock, "a user may install a failed version again over BLE, and it may work then") {
    install(UpdatePath::Wifi, "2.0");
    restart(false);
    install(UpdatePath::Ble, "2.0");
    CHECK(restart(true) == UpdatePath::Ble);
    log->pass_trial("2.0");
    CHECK(log->last_result() == "2.0に更新しました");
}

TEST_CASE_FIXTURE(Clock, "the list of failed versions forgets the oldest ones before it gets too long") {
    const std::string long_version(28, 'x');
    for (int i = 100; i < 300; ++i) {
        install(UpdatePath::Wifi, long_version + std::to_string(i));
        restart(false);
    }
    CHECK(!log->has_failed(long_version + "100"));
    CHECK(log->has_failed(long_version + "299"));
    CHECK(log->has_failed(long_version + "250"));
    for (const auto &[key, value] : storage.values) CHECK(value.size() < 4000);
}

}  // namespace
}  // namespace netbell
