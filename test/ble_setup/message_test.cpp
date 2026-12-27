#include "message.h"

#include <doctest/doctest.h>

#include <string>
#include <vector>

namespace netbell {
namespace {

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
    CHECK(reader.add("\x02" + piece)->size() == 8192);
}

}  // namespace
}  // namespace netbell
