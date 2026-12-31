#include "message.h"

#include <doctest/doctest.h>

#include <string>
#include <vector>

namespace netbell {
namespace {

std::vector<std::string> split_message(std::string_view message, std::size_t piece_size) {
    std::vector<std::string> pieces;
    send_message(message, piece_size, [&](const std::string &piece) {
        pieces.push_back(piece);
        return true;
    });
    return pieces;
}

TEST_CASE("a large response stops immediately when a notification fails") {
    int calls = 0;
    CHECK_FALSE(send_message(std::string(24000, 'x'), 20, [&](const std::string &piece) {
        CHECK(piece.size() == 20);
        return ++calls < 3;
    }));
    CHECK(calls == 3);
}

TEST_CASE("a full alarm list leaves time to drain Bluetooth events between bursts") {
    for (const std::size_t size : {20, 256, 257, 512}) {
        const int limit = size > 256 ? 2 : 4;
        int queued = 0;
        int pauses = 0;
        std::string received;
        const auto send = [&](const std::string &piece) {
            received += piece.substr(1);
            return ++queued <= limit;
        };
        const auto pause = [&] {
            CHECK(queued == limit);
            queued = 0;
            ++pauses;
        };
        const std::string list(24'000, 'x');
        REQUIRE(send_message(list, size, send, pause));
        CHECK(received == list);
        CHECK(pauses == static_cast<int>((list.size() - 1) / (size - 1)) / limit);
        CHECK(queued > 0);
        queued = 0;
        pauses = 0;
        CHECK(send_message(std::string(limit * (size - 1), 'x'), size, send, pause));
        CHECK(pauses == 0);
    }
}

TEST_CASE("every piece tells whether it is the first or the last one") {
    CHECK(split_message("", 20) == std::vector<std::string>{"\x03"});
    CHECK(split_message("abc", 4) == std::vector<std::string>{"\x03" "abc"});
    CHECK(split_message("abcd", 4) == std::vector<std::string>{"\x01" "abc", "\x02" "d"});
    CHECK(split_message("abcdefgh", 4) ==
          std::vector<std::string>{"\x01" "abc", std::string("\x00" "def", 4), "\x02" "gh"});
}

TEST_CASE("a message comes out as it went in") {
    MessageReader reader;
    for (const std::size_t size : {0, 1, 19, 20, 38, 39, 5000, 8192}) {
        const std::string message(size, 'x');
        const auto pieces = split_message(message, 20);
        for (std::size_t i = 0; i + 1 < pieces.size(); ++i) CHECK(!reader.add(pieces[i]));
        CHECK(reader.add(pieces.back()) == message);
    }
}

TEST_CASE("a new message replaces one that was not finished") {
    MessageReader reader;
    CHECK(!reader.add("\x01" "old"));
    CHECK(!reader.add("\x01" "new"));
    CHECK(reader.add("\x02" "er") == "newer");
}

TEST_CASE("an empty piece does nothing") {
    MessageReader reader;
    CHECK(!reader.add("\x01" "ab"));
    CHECK(!reader.add(""));
    CHECK(reader.add("\x02" "c") == "abc");
}

TEST_CASE("a message cannot fill the memory") {
    MessageReader reader;
    const std::string piece(500, 'x');
    CHECK(!reader.add("\x01" + piece));
    for (int i = 0; i < 100; ++i) CHECK(!reader.add('\0' + piece));
    CHECK(reader.add("\x02" + piece) == "");
    CHECK(reader.add("\x03" "ok") == "ok");
}

TEST_CASE("an oversized message never executes a complete prefix") {
    MessageReader reader;
    std::string command = R"({"op":"stop"})";
    command.resize(8192, ' ');
    auto pieces = split_message(command + " ", 512);
    for (std::size_t i = 0; i + 1 < pieces.size(); ++i) CHECK_FALSE(reader.add(pieces[i]));
    CHECK(reader.add(pieces.back()) == "");
    CHECK(reader.add("\x02" "orphan") == "");
    CHECK(reader.add("\x07" "reserved") == "");
    CHECK(reader.add("\x03" "next") == "next");
    CHECK(split_message(command, 1).empty());
    CHECK(split_message(command, 0).empty());
}

}  // namespace
}  // namespace netbell
