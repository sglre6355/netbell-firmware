#include "files/file_store.h"

#include <algorithm>

#include "../core/simulation.h"
#include "face_builder.h"
#include "sound_builder.h"

namespace netbell {
namespace {

// Like the real one: erased bits are 1, and writing can only turn them into 0.
struct FakeFlash : Flash {
    bool read(std::size_t offset, std::span<std::uint8_t> buffer) const override {
        if (fail_reads || offset == fail_offset) return false;
        REQUIRE(offset + buffer.size() <= bytes.size());
        std::copy_n(bytes.begin() + static_cast<long>(offset), buffer.size(), buffer.begin());
        return true;
    }
    bool erase(std::size_t offset, std::size_t size) override {
        REQUIRE(offset % kSectorSize == 0);
        REQUIRE(size % kSectorSize == 0);
        REQUIRE(offset + size <= bytes.size());
        for (std::size_t at = offset; at < offset + size; at += kSectorSize) {
            if (!step()) return false;
            std::fill_n(bytes.begin() + static_cast<long>(at), kSectorSize, 0xFF);
        }
        return true;
    }
    bool write(std::size_t offset, std::span<const std::uint8_t> content) override {
        REQUIRE(offset + content.size() <= bytes.size());
        if (!step()) return false;
        for (const std::uint8_t byte : content) {
            REQUIRE(bytes[offset] == 0xFF);
            bytes[offset++] &= byte;
        }
        return true;
    }
    bool step() {
        ++steps;
        if (steps_left > 0) --steps_left;
        return steps_left != 0;
    }
    std::vector<std::uint8_t> bytes = std::vector<std::uint8_t>(1728 * 1024, 0xFF);
    int steps = 0;
    bool fail_reads = false;
    std::size_t fail_offset = 1728 * 1024;
    int steps_left = -1;  // the last one no longer works, and nothing after it. Or never.
};

const std::string kDefault = R"({"name":"default","layers":[]})";

struct StoreFixture {
    StoreFixture() { start(); }
    void start(bool after_crash = false) {
        flash.steps_left = -1;
        store = std::make_unique<FileStore>(flash, storage, kDefault);
        store->start(after_crash);
        store->set_listener([this](const FileStatus &now) { status = now; });
    }
    // The result of the last piece
    std::string upload(FileKind kind, const std::string &file, std::size_t piece_size = 511) {
        auto upload = store->start_upload(kind, file.size());
        if (!upload) return upload.error();
        for (std::size_t at = 0; at < file.size(); at += piece_size) {
            const auto result = (*upload)->add(std::string_view(file).substr(at, piece_size));
            if (!result) return result.error();
            CHECK(*result == (at + piece_size >= file.size()));
        }
        return "ok";
    }
    FakeFlash flash;
    FakeStorage storage;
    std::unique_ptr<FileStore> store;
    FileStatus status;
};

std::string face_file(const std::string &name, std::size_t image_size = 100'000) {
    return FaceBuilder{R"({"type":"image","image":0})", {jpeg(480, 480) + std::string(image_size, 'x')}, name}.build();
}

TEST_CASE_FIXTURE(StoreFixture, "an empty flash gets the default face") {
    CHECK(status.face == "default");
    CHECK(!status.has_sound);
    CHECK(store->face()->description.name == "default");
    CHECK(!store->sound());
    const int steps = flash.steps;
    start();
    CHECK(flash.steps == steps);
    CHECK(status.face == "default");
}

TEST_CASE_FIXTURE(StoreFixture, "a new face is used at once and after a restart") {
    const std::string file = face_file("sea");
    const int version = status.face_version;
    const auto old_face = store->face();
    CHECK(upload(FileKind::Face, file) == "ok");
    CHECK(status.face == "sea");
    CHECK(status.face_version != version);
    CHECK(to_text(store->face()->file) == file);
    CHECK(old_face->description.name == "default");
    start();
    CHECK(status.face == "sea");
    CHECK(to_text(store->face()->file) == file);
}

TEST_CASE_FIXTURE(StoreFixture, "read failures at startup leave a valid face in flash") {
    const auto original = face_file("sea");
    REQUIRE(upload(FileKind::Face, original) == "ok");
    const int before = flash.steps;
    SUBCASE("cannot read the file size") { flash.fail_offset = 4; }
    SUBCASE("cannot read a block while checking the CRC") { flash.fail_offset = 12 + 4096; }
    start();
    CHECK(status.face == "default");
    CHECK(flash.steps == before);
    flash.fail_offset = flash.bytes.size();
    REQUIRE(store->face());
    CHECK(to_text(store->face()->file) == original);
    CHECK(status.face == "sea");
    start();
    CHECK(status.face == "sea");
    CHECK(flash.steps == before);
}

TEST_CASE_FIXTURE(StoreFixture, "a display fallback must never be used as the backup for an upload") {
    REQUIRE(upload(FileKind::Face, face_file("sea")) == "ok");
    start();
    const int before = flash.steps;
    flash.fail_reads = true;
    CHECK(store->face()->description.name == "default");
    CHECK(upload(FileKind::Face, face_file("another")) == "storage");
    CHECK(flash.steps == before);
    flash.fail_reads = false;
    CHECK(store->face()->description.name == "sea");
    CHECK(upload(FileKind::Face, face_file("another")) == "ok");
    CHECK(status.face == "another");
}

TEST_CASE_FIXTURE(StoreFixture, "files of any size arrive in pieces of any size") {
    for (const std::size_t size :
         {std::size_t{0}, 4096 - face_file("a", 0).size(), std::size_t{4096}, std::size_t{9000}}) {
        for (const std::size_t piece : {1, 511, 4096, 5000, 100'000}) {
            CAPTURE(size);
            CAPTURE(piece);
            const std::string file = face_file("a", size);
            CHECK(upload(FileKind::Face, file, piece) == "ok");
            CHECK(to_text(store->face()->file) == file);
        }
    }
}

TEST_CASE_FIXTURE(StoreFixture, "the largest files fit, larger ones are refused") {
    const std::size_t overhead = face_file("a", 0).size() + 5;  // the size has more digits
    std::string file = face_file("a", 1280 * 1024 - overhead);
    CHECK(file.size() == 1280 * 1024);
    CHECK(upload(FileKind::Face, file, 4096) == "ok");
    const std::string sound = sound_file(448 * 1024 - sound_file(0).size());
    CHECK(upload(FileKind::Sound, sound, 4096) == "ok");
    CHECK(to_text(store->sound()->file) == sound);
    CHECK(to_text(store->face()->file) == file);
    CHECK(upload(FileKind::Face, std::string(1280 * 1024 + 1, 'x')) == "file");
    CHECK(upload(FileKind::Sound, std::string(448 * 1024 + 1, 'x')) == "file");
    CHECK(upload(FileKind::Sound, "") == "file");
}

TEST_CASE_FIXTURE(StoreFixture, "a file that is not valid leaves the old face") {
    const std::string good = face_file("good");
    REQUIRE(upload(FileKind::Face, good) == "ok");
    std::string bad = face_file("bad", 200'000);
    bad[150'000] ^= 1;
    const FileStatus before = status;
    CHECK(upload(FileKind::Face, bad) == "file");
    CHECK(status == before);
    CHECK(to_text(store->face()->file) == good);
    start();
    CHECK(to_text(store->face()->file) == good);
}

TEST_CASE_FIXTURE(StoreFixture, "a file of the wrong kind does not even touch the flash") {
    REQUIRE(upload(FileKind::Sound, sound_file()) == "ok");
    const int steps = flash.steps;
    CHECK(upload(FileKind::Sound, face_file("a")) == "file");
    CHECK(upload(FileKind::Face, sound_file(9000)) == "file");
    CHECK(flash.steps == steps);
    CHECK(status.has_sound);
}

TEST_CASE_FIXTURE(StoreFixture, "reject a damaged small face or impossible header before erasing the old face") {
    const std::string original = face_file("original");
    REQUIRE(upload(FileKind::Face, original) == "ok");
    const int steps = flash.steps;
    const auto status_before = status;
    std::string small = face_file("small", 0);
    REQUIRE(small.size() < Flash::kSectorSize);
    small.back() ^= 1;
    CHECK(upload(FileKind::Face, small, 7) == "file");
    std::string big = face_file("big");
    big[14] = 1;  // a description over 64 KB
    CHECK(upload(FileKind::Face, big) == "file");
    CHECK(flash.steps == steps);
    CHECK(status == status_before);
    start();
    CHECK(to_text(store->face()->file) == original);
}

TEST_CASE_FIXTURE(StoreFixture, "an upload that breaks off leaves the old face") {
    const std::string good = face_file("good", 50'000);
    REQUIRE(upload(FileKind::Face, good) == "ok");
    const std::string next = face_file("next");
    {
        auto upload = *store->start_upload(FileKind::Face, next.size());
        REQUIRE(upload->add(next.substr(0, 70'000)));
        CHECK(store->face()->description.name == "good");
    }
    CHECK(status.face == "good");
    start();
    CHECK(to_text(store->face()->file) == good);
}

TEST_CASE_FIXTURE(StoreFixture, "nothing can follow a refusal, and no upload may be longer than announced") {
    auto upload = *store->start_upload(FileKind::Face, 20);
    CHECK(upload->add(std::string(21, 'x')).error() == std::string("file"));
    CHECK(upload->add("x").error() == std::string("file"));
    upload.reset();
    const std::string file = face_file("a");
    upload = *store->start_upload(FileKind::Face, file.size());
    REQUIRE(upload->add(file.substr(0, 90'000)));
    CHECK(upload->add(std::string(file.size() - 90'000 + 1, 'x')).error() == std::string("file"));
}

TEST_CASE_FIXTURE(StoreFixture, "there is one upload at a time") {
    auto first = store->start_upload(FileKind::Face, 100);
    REQUIRE(first);
    CHECK(store->start_upload(FileKind::Sound, 100).error() == std::string("busy"));
    CHECK(!store->claim_reset());
    first->reset();
    CHECK(store->start_upload(FileKind::Sound, 100));
    CHECK(store->claim_reset());
    store->reset_face();
    CHECK(store->claim_reset());
}

TEST_CASE_FIXTURE(StoreFixture, "a power cut at any moment of an upload leaves a valid face") {
    const std::string next = face_file("next", 20'000);
    int defaults = 0, goods = 0;
    for (int steps = 1; steps < 60; ++steps) {
        CAPTURE(steps);
        start();
        REQUIRE(upload(FileKind::Face, face_file("good", 30'000)) == "ok");
        flash.steps_left = steps;
        const std::string result = upload(FileKind::Face, next);
        flash.steps_left = -1;
        start();
        CHECK((status.face == "good" || status.face == "default" || status.face == "next"));
        CHECK((result != "ok" || status.face == "next"));
        CHECK(store->face()->description.name == status.face);
        defaults += status.face == "default";
        goods += status.face == "good";
    }
    CHECK(defaults > 0);
    CHECK(goods >= 1);
}

TEST_CASE_FIXTURE(StoreFixture, "an incompatible WAV header leaves the previous sound in flash") {
    const auto original = sound_file();
    REQUIRE(upload(FileKind::Sound, original) == "ok");
    const int before = flash.steps;
    const auto data = chunk("data", std::string(5000, 'x'));
    for (const auto &format : {wav_format(1), wav_format(0x11, 2), wav_format(0x11, 1, 44100)}) {
        CHECK(upload(FileKind::Sound, wav(chunk("LIST", "odd") + format + data)) == "file");
    }
    CHECK(upload(FileKind::Sound, wav(wav_format())) == "file");
    CHECK(flash.steps == before);
    REQUIRE(status.has_sound);
    start();
    REQUIRE(store->sound());
    CHECK(to_text(store->sound()->file) == original);
}

TEST_CASE_FIXTURE(StoreFixture, "sound headers may cross the first flash sector") {
    for (const int length : {4050, 4064, 4074, 5000}) {
        const auto file = wav(chunk("LIST", std::string(length, 'a')) + wav_format() + chunk("data", "abcde"));
        REQUIRE(upload(FileKind::Sound, file) == "ok");
        REQUIRE(store->sound());
        CHECK(to_text(store->sound()->file) == file);
    }
}

TEST_CASE_FIXTURE(StoreFixture, "the previous sound stays playable until the replacement is complete") {
    const std::string first = sound_file(20'000), second = sound_file(5000);
    REQUIRE(upload(FileKind::Sound, first) == "ok");
    CHECK(status.has_sound);
    const auto playing = store->sound();
    REQUIRE(playing);
    CHECK(playing->data.size == 20'000);
    CHECK(store->sound() == playing);
    REQUIRE(upload(FileKind::Sound, second) == "ok");
    CHECK(to_text(store->sound()->file) == second);
    CHECK(to_text(playing->file) == first);
    {
        auto upload = *store->start_upload(FileKind::Sound, first.size());
        REQUIRE(upload->add(first.substr(0, 10'000)));
        CHECK(status.has_sound);
        REQUIRE(store->sound());
        CHECK(to_text(store->sound()->file) == second);
    }
    CHECK(status.has_sound);
    start();
    REQUIRE(store->sound());
    CHECK(to_text(store->sound()->file) == second);
}

TEST_CASE_FIXTURE(StoreFixture, "a late WAV error or an unreadable backup keeps the previous sound") {
    const auto original = sound_file(10'000);
    REQUIRE(upload(FileKind::Sound, original) == "ok");
    const int before = flash.steps;
    SUBCASE("bad format behind a long metadata chunk") {
        const auto file = wav(chunk("LIST", std::string(5000, 'x')) + wav_format(1) + chunk("data", "abcdef"));
        CHECK(upload(FileKind::Sound, file) == "file");
        CHECK(flash.steps > before);
    }
    SUBCASE("the previous sound cannot be loaded") {
        flash.fail_reads = true;
        CHECK(upload(FileKind::Sound, sound_file(5000)) == "storage");
        flash.fail_reads = false;
        CHECK(flash.steps == before);
    }
    start();
    REQUIRE(store->sound());
    CHECK(to_text(store->sound()->file) == original);
}

TEST_CASE_FIXTURE(StoreFixture, "failed sound recovery cannot leave a playable partial file") {
    REQUIRE(upload(FileKind::Sound, sound_file()) == "ok");
    const auto replacement = sound_file(10'000);
    auto partial = *store->start_upload(FileKind::Sound, replacement.size());
    REQUIRE(partial->add(replacement.substr(0, 8000)));
    flash.steps_left = 1;
    partial.reset();
    CHECK_FALSE(status.has_sound);
    CHECK_FALSE(store->sound());
    start();
    CHECK_FALSE(status.has_sound);
    CHECK(upload(FileKind::Sound, replacement) == "ok");
    CHECK(status.has_sound);
}

TEST_CASE_FIXTURE(StoreFixture, "the default face can be brought back") {
    REQUIRE(upload(FileKind::Face, face_file("a")) == "ok");
    REQUIRE(store->claim_reset());
    store->reset_face();
    CHECK(status.face == "default");
    CHECK(store->face()->description.name == "default");
    start();
    CHECK(status.face == "default");
}

TEST_CASE_FIXTURE(StoreFixture, "a factory reset removes both files") {
    REQUIRE(upload(FileKind::Face, face_file("a")) == "ok");
    REQUIRE(upload(FileKind::Sound, sound_file()) == "ok");
    FileStore::erase(flash);
    start();
    CHECK(status.face == "default");
    CHECK(!status.has_sound);
}

TEST_CASE_FIXTURE(StoreFixture, "two crashes in a row, each soon after the start, bring back the default face") {
    REQUIRE(upload(FileKind::Face, face_file("a")) == "ok");
    start(true);
    CHECK(status.face == "a");
    start(true);
    CHECK(status.face == "default");
    REQUIRE(upload(FileKind::Face, face_file("a")) == "ok");
    start(true);
    CHECK(status.face == "a");
}

TEST_CASE_FIXTURE(StoreFixture, "a damaged crash counter cannot trigger an early face reset") {
    REQUIRE(upload(FileKind::Face, face_file("sea")) == "ok");
    for (const char *value : {"2147483647", "1 extra", "-9", "2"}) {
        storage.values["face_crashes"] = value;
        start(true);
        CHECK(status.face == "sea");
        CHECK(storage.values["face_crashes"] == "1");
    }
    start(true);
    CHECK(status.face == "default");
}

TEST_CASE_FIXTURE(StoreFixture, "crashes that are not in a row or come late do not count") {
    REQUIRE(upload(FileKind::Face, face_file("a")) == "ok");
    for (int i = 0; i < 3; ++i) {
        start(true);
        start(false);
    }
    for (int i = 0; i < 3; ++i) {
        store->has_run_long();
        start(true);
        CHECK(status.face == "a");
        store->has_run_long();
        start(true);
    }
    CHECK(status.face == "a");
}

}  // namespace
}  // namespace netbell
