#include "files/face_file.h"

#include <doctest/doctest.h>

#include <fstream>
#include <sstream>

#include "face_builder.h"

namespace netbell {
namespace {

using Type = FaceLayer::Type;

std::optional<FaceDescription> read(const std::string &file) { return read_face(source_of(file)); }
bool accepts(const std::string &layers, const std::vector<std::string> &images = {}) {
    return read(FaceBuilder{layers, images}.build()).has_value();
}

std::string read_text(const std::string &path) {
    std::ifstream in(path);
    REQUIRE(in);
    std::stringstream text;
    text << in.rdbuf();
    return text.str();
}

TEST_CASE("the default face is valid") {
    const auto face = read(to_text(make_face(read_text(DEFAULT_FACE))));
    REQUIRE(face);
    CHECK(face->name == "アナログ");
    CHECK(face->layers.size() == 8);
}

TEST_CASE("the example in the documentation is valid with images that fit") {
    const std::string document = read_text(DOCS_DIR "/clock-faces.md");
    const std::size_t start = document.find("```json\n") + 8;
    std::string description = document.substr(start, document.find("```", start) - start);
    const std::string first = jpeg(480, 480) + std::string(48211 - jpeg(480, 480).size(), 'x');
    const auto face = read(FaceBuilder::with_images(description, first + png(20, 160) + std::string(3120 - 44, 'x')));
    REQUIRE(face);
    CHECK(face->images[0].width == 480);
    CHECK(face->images[1].is_png);
    CHECK(face->layers[1].color == 0xF5F0E1);
    CHECK(face->layers[1].x == 240);
    CHECK(face->layers[1].image == -1);
    CHECK(face->layers[2].pivot_y == 150);
}

TEST_CASE("a damaged file is refused") {
    const std::string file = FaceBuilder{R"({"type":"image","image":0})", {jpeg(10, 10)}}.build();
    REQUIRE(read(file));
    for (std::size_t i = 0; i < file.size(); ++i) {
        CAPTURE(i);
        std::string damaged = file;
        damaged[i] ^= 4;
        CHECK_FALSE(read(damaged));
        CHECK_FALSE(read(file.substr(0, i)));
    }
    CHECK_FALSE(read(file + "x"));
}

TEST_CASE("a file with the right CRC but wrong sizes is refused") {
    std::string file = FaceBuilder{""}.build();
    REQUIRE(read(file));
    for (const std::uint32_t size : {0u, 1u, 17u, 1000u, 0xFFFFFFFFu, 0xFFFFFFF0u}) {
        std::string changed = file;
        for (int i = 0; i < 4; ++i) changed[12 + i] = static_cast<char>(size >> 8 * i);
        CHECK_FALSE(read(FaceBuilder::with_crc(changed)));
    }
    for (const char *images :
         {R"([{"offset":0,"size":99}])", R"([{"offset":-1,"size":44}])", R"([{"offset":1,"size":44}])",
          R"([{"offset":2147483647,"size":2147483647}])", R"([{"size":44}])", "[7]", "7"}) {
        CAPTURE(std::string(images));
        const std::string description = R"({"name":"a","layers":[],"images":)" + std::string(images) + "}";
        CHECK_FALSE(read(FaceBuilder::with_images(description, png(10, 10))));
    }
}

TEST_CASE("a name has up to 32 characters") {
    std::string name;
    for (int i = 0; i < 32; ++i) name += "字";
    CHECK(read(FaceBuilder{"", {}, name}.build()));
    CHECK_FALSE(read(FaceBuilder{"", {}, name + "x"}.build()));
    CHECK_FALSE(read(FaceBuilder{"", {}, "\xFF"}.build()));
    CHECK_FALSE(read(to_text(make_face(R"({"layers":[]})"))));
}

TEST_CASE("unknown fields do no harm, but unknown layers are refused") {
    CHECK(read(FaceBuilder{"", {}, "a", R"(,"author":{"x":1})"}.build()));
    CHECK(accepts(R"({"type":"circle","radius":5,"color":"#ffFF00","shadow":true})"));
    CHECK_FALSE(accepts(R"({"type":"video"})"));
    CHECK_FALSE(accepts(R"({"radius":5})"));
    CHECK_FALSE(accepts("7"));
}

TEST_CASE("a valid CRC cannot hide trailing data or a truncated face name") {
    CHECK_FALSE(read(to_text(make_face(R"({"name":"a","images":[],"layers":[]} {})"))));
    CHECK_FALSE(read(to_text(make_face(R"({"name":"a\u0000b","images":[],"layers":[]})"))));
    CHECK(read(to_text(make_face(R"({"name":"{}[]","images":[],"layers":[]}  )"))));
}

TEST_CASE("a text that is nested too deeply is refused") {
    CHECK_FALSE(read(FaceBuilder{"", {}, "a", ",\"x\":" + std::string(10'000, '[')}.build()));
}

TEST_CASE("every layer needs its fields, with values that fit") {
    for (const char *layer : {
             R"({"type":"ticks","count":360,"radius":480,"length":1,"width":1,"color":"#000000"})",
             R"({"type":"numerals","radius":186,"font":40,"color":"#000000"})",
             R"({"type":"hand","shows":"second","length":200,"width":3,"color":"#000000"})",
             R"({"type":"text","shows":"date","font":24,"color":"#000000","x":-480,"y":960})",
             R"({"type":"notes","width":272})",
         }) {
        CAPTURE(std::string(layer));
        CHECK(accepts(layer));
    }
    for (const char *layer : {
             R"({"type":"ticks","count":361,"radius":480,"length":1,"width":1,"color":"#000000"})",
             R"({"type":"ticks","count":0,"radius":480,"length":1,"width":1,"color":"#000000"})",
             R"({"type":"ticks","count":12,"radius":481,"length":1,"width":1,"color":"#000000"})",
             R"({"type":"ticks","count":12,"radius":10.5,"length":1,"width":1,"color":"#000000"})",
             R"({"type":"circle","radius":5})",
             R"({"type":"circle","radius":5,"color":"000000"})",
             R"({"type":"circle","radius":5,"color":"#00000g"})",
             R"({"type":"circle","radius":5,"color":"#000000","x":961})",
             R"({"type":"circle","radius":5,"color":"#000000","y":"1"})",
             R"({"type":"hand","shows":"time","length":200,"width":3,"color":"#000000"})",
             R"({"type":"hand","length":200,"width":3,"color":"#000000"})",
             R"({"type":"text","shows":"date","font":40,"color":"#000000"})",
             R"({"type":"text","shows":"time","font":30,"color":"#000000"})",
             R"({"type":"notes"})",
             R"({"type":"image","image":0})",
             R"({"type":"image"})",
         }) {
        CAPTURE(std::string(layer));
        CHECK_FALSE(accepts(layer));
    }
}

TEST_CASE("images have to be a baseline JPEG or a PNG within the limits") {
    const std::string image = R"({"type":"image","image":0})";
    CHECK(accepts(image, {jpeg(480, 480)}));
    CHECK(accepts(image, {jpeg(480, 480, '\xC0', 1)}));
    CHECK(accepts(image, {png(1, 1)}));
    CHECK_FALSE(accepts(image, {jpeg(481, 480)}));
    CHECK_FALSE(accepts(image, {jpeg(480, 481)}));
    CHECK_FALSE(accepts(image, {jpeg(0, 10)}));
    CHECK_FALSE(accepts(image, {jpeg(10, 10, '\xC2')}));  // progressive
    CHECK_FALSE(accepts(image, {jpeg(10, 10, '\xC0', 4)}));
    CHECK_FALSE(accepts(image, {"GIF89a" + std::string(40, 'x')}));
    CHECK_FALSE(accepts(image, {png(10, 10).substr(0, 20)}));
    CHECK_FALSE(accepts(image, {std::string("\xFF\xD8\xFF\xFF\xFF\xFF", 6) + std::string(30, '\xFF')}));
    CHECK_FALSE(accepts(image, {std::string("\xFF\xD8\xFF\xE0\0\0", 6) + std::string(30, '\0')}));
}

TEST_CASE("digits need 11 cells and may be wider than the display") {
    const std::string digits = R"({"type":"digits","shows":"time","image":0})";
    CHECK(accepts(digits, {png(11 * 66, 120)}));
    CHECK_FALSE(accepts(digits, {png(11 * 66 + 1, 120)}));
    CHECK_FALSE(accepts(digits, {png(11 * 187, 120)}));  // more than 2048
    CHECK_FALSE(accepts(R"({"type":"image","image":0})", {png(11 * 66, 120)}));
    CHECK_FALSE(accepts(R"({"type":"digits","shows":"date","image":0})", {png(11 * 66, 120)}));
}

TEST_CASE("an animation has JPEG images of one size") {
    const auto animation = [](int first, int count, int fps) {
        return R"({"type":"animation","first":)" + std::to_string(first) + R"(,"count":)" + std::to_string(count) +
               R"(,"fps":)" + std::to_string(fps) + "}";
    };
    const std::vector<std::string> images = {png(480, 480), jpeg(480, 480), jpeg(480, 480), jpeg(100, 480)};
    CHECK(accepts(animation(1, 2, 15), images));
    CHECK_FALSE(accepts(animation(0, 2, 15), images));
    CHECK_FALSE(accepts(animation(1, 3, 15), images));
    CHECK_FALSE(accepts(animation(1, 4, 15), images));
    CHECK_FALSE(accepts(animation(1, 2, 16), images));
    CHECK_FALSE(accepts(animation(1, 2, 0), images));
    CHECK_FALSE(accepts(animation(1, 2, 15) + "," + animation(1, 2, 15), images));
}

TEST_CASE("the decoded images have to fit into the memory") {
    const std::string layer = R"({"type":"image","image":0})";
    const std::vector<std::string> images = {jpeg(480, 480)};
    CHECK(accepts(layer + "," + layer + "," + layer, images));
    CHECK_FALSE(accepts(layer + "," + layer + "," + layer + "," + layer, images));
}

TEST_CASE("a face has up to 32 layers") {
    std::string layers = R"({"type":"notes","width":9})";
    for (int i = 1; i < 32; ++i) layers += R"(,{"type":"notes","width":9})";
    CHECK(accepts(layers));
    CHECK_FALSE(accepts(layers + R"(,{"type":"notes","width":9})"));
}

}  // namespace
}  // namespace netbell
