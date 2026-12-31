#include "download.h"

#include <doctest/doctest.h>

#include <array>
#include <vector>

namespace netbell {
namespace {

struct Server {
    std::vector<int> responses;
    int requests = 0;
    bool secure = true;
    bool downgrade = false;
    bool location = true;

    bool https() const { return secure; }
    int open() { return responses.at(requests++); }
    bool redirect() {
        if (downgrade) secure = false;
        return location;
    }
};

TEST_CASE("download services can redirect, but only a limited number of times over HTTPS") {
    Server chain{{301, 302, 303, 307, 308, 200}};
    CHECK(open_download(chain));
    CHECK(chain.requests == 6);

    Server loop{{302, 302, 302, 302, 302, 302, 200}};
    CHECK_FALSE(open_download(loop));
    CHECK(loop.requests == 6);

    Server insecure{{302, 200}};
    insecure.downgrade = true;
    CHECK_FALSE(open_download(insecure));
    CHECK(insecure.requests == 1);

    Server broken{{301}};
    broken.location = false;
    CHECK_FALSE(open_download(broken));
    for (const int code : {-1, 204, 206, 304, 401, 404, 503}) {
        Server error{{code}};
        CHECK_FALSE(open_download(error));
    }
}

TEST_CASE("a fragmented header must arrive in full and every read must make progress") {
    std::array<char, 8> header{};
    int reads = 0;
    const auto read = [&](std::span<char> part) {
        ++reads;
        part.front() = '0' + reads;
        return 1;
    };
    CHECK(read_header(header, read));
    CHECK(std::string_view(header.data(), header.size()) == "12345678");
    for (const int error : {0, -1, -11}) {
        reads = 0;
        CHECK_FALSE(read_header(header, [&](std::span<char>) { return ++reads == 1 ? 3 : error; }));
        CHECK(reads == 2);
    }
}

TEST_CASE("the version must fit its descriptor and one line of the log") {
    CHECK(image_version("1.2.3") == "1.2.3");
    CHECK_FALSE(image_version(""));
    CHECK_FALSE(image_version("version\n2"));
    CHECK_FALSE(image_version("\xff"));
    std::array<char, 32> field;
    field.fill('a');
    CHECK_FALSE(image_version(field));
    field.back() = '\0';
    CHECK(image_version(field) == std::string(31, 'a'));
}

}  // namespace
}  // namespace netbell
