#include "files/face_file.h"

#include <algorithm>
#include <array>
#include <cstring>

#include "cJSON.h"
#include "core/text.h"
#include "image_header.h"

namespace netbell {
namespace {

using Type = FaceLayer::Type;
using Shows = FaceLayer::Shows;

constexpr std::string_view kMagic = "NBF1";
constexpr std::size_t kSizeAt = 4, kCrcAt = 8, kDescriptionSizeAt = 12, kDescriptionAt = 16;
constexpr std::size_t kLongestDescription = 16 * 1024;

constexpr int kLongestName = 32;
constexpr int kMostLayers = 32;
constexpr int kLongestStrip = 2048;  // an image with digits may be wider than the display
constexpr int kDigitCells = 11;
constexpr std::size_t kMostDecodedBytes = 1536 * 1024;

// The same CRC as in zlib. It works on 4 bits at a time, which needs only a small table.
class Crc {
public:
    void add(std::span<const std::uint8_t> bytes) {
        for (const std::uint8_t byte : bytes) {
            value_ = kTable[(value_ ^ byte) & 15] ^ value_ >> 4;
            value_ = kTable[(value_ ^ byte >> 4) & 15] ^ value_ >> 4;
        }
    }
    std::uint32_t get() const { return ~value_; }

private:
    static constexpr std::array<std::uint32_t, 16> kTable = [] {
        std::array<std::uint32_t, 16> table;
        for (std::uint32_t i = 0; i < table.size(); ++i) {
            table[i] = i;
            for (int bit = 0; bit < 4; ++bit) table[i] = table[i] >> 1 ^ (table[i] & 1 ? 0xEDB88320 : 0);
        }
        return table;
    }();
    std::uint32_t value_ = 0xFFFFFFFF;
};

bool has_right_crc(const Source &file) {
    Crc crc;
    std::vector<std::uint8_t> buffer(4096);
    for (std::size_t at = kDescriptionSizeAt; at < file.size();) {
        const auto piece = std::span(buffer).first(std::min(buffer.size(), file.size() - at));
        if (!file.read(at, piece)) return false;
        crc.add(piece);
        at += piece.size();
    }
    return crc.get() == file.read_number(kCrcAt);
}

// --- The description ---

const cJSON *get(const cJSON *json, const char *name) { return cJSON_GetObjectItemCaseSensitive(json, name); }

bool read_number(const cJSON *json, const char *name, int min, int max, int &value) {
    const cJSON *field = get(json, name);
    if (!cJSON_IsNumber(field) || field->valuedouble != field->valueint) return false;
    value = field->valueint;
    return value >= min && value <= max;
}

bool read_size(const cJSON *json, const char *name, int &value) {
    return read_number(json, name, 1, kDisplaySize, value);
}

bool read_position(const cJSON *json, const char *name, int &value) {
    return read_number(json, name, -kDisplaySize, 2 * kDisplaySize, value);
}

bool read_color(const cJSON *json, FaceLayer &layer) {
    const cJSON *field = get(json, "color");
    if (!cJSON_IsString(field)) return false;
    const std::string_view text = field->valuestring;
    if (text.size() != 7 || text[0] != '#') return false;
    layer.color = 0;
    for (const char c : text.substr(1)) {
        const int digit = c >= '0' && c <= '9'   ? c - '0'
                          : c >= 'a' && c <= 'f' ? c - 'a' + 10
                          : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                                 : -1;
        if (digit < 0) return false;
        layer.color = layer.color << 4 | digit;
    }
    return true;
}

bool read_font(const cJSON *json, FaceLayer &layer) {
    return read_number(json, "font", 24, 120, layer.font) &&
           (layer.font == 24 || layer.font == 40 || layer.font == 120);
}

bool read_shows(const cJSON *json, std::initializer_list<Shows> allowed, FaceLayer &layer) {
    constexpr std::pair<std::string_view, Shows> kNames[] = {{"time", Shows::Time},
                                                             {"date", Shows::Date},
                                                             {"hour", Shows::Hour},
                                                             {"minute", Shows::Minute},
                                                             {"second", Shows::Second}};
    const cJSON *field = get(json, "shows");
    if (!cJSON_IsString(field)) return false;
    const auto name =
        std::ranges::find(kNames, std::string_view(field->valuestring), &std::pair<std::string_view, Shows>::first);
    if (name == std::end(kNames)) return false;
    layer.shows = name->second;
    return std::ranges::contains(allowed, layer.shows);
}

bool read_image(const cJSON *json, const char *name, const std::vector<FaceImage> &images, FaceLayer &layer) {
    return read_number(json, name, 0, static_cast<int>(images.size()) - 1, layer.image);
}

bool fits_display(const FaceImage &image) { return image.width <= kDisplaySize; }

bool read_animation(const cJSON *json, const std::vector<FaceImage> &images, FaceLayer &layer) {
    if (!read_image(json, "first", images, layer) || !read_number(json, "fps", 1, 15, layer.fps) ||
        !read_number(json, "count", 1, static_cast<int>(images.size()) - layer.image, layer.count)) {
        return false;
    }
    const FaceImage &first = images[layer.image];
    return std::ranges::all_of(std::span(images).subspan(layer.image, layer.count), [&](const FaceImage &image) {
        return !image.is_png && fits_display(image) && image.width == first.width && image.height == first.height;
    });
}

bool read_hand(const cJSON *json, const std::vector<FaceImage> &images, FaceLayer &layer) {
    if (!read_shows(json, {Shows::Hour, Shows::Minute, Shows::Second}, layer)) return false;
    if (!get(json, "image")) {
        return read_size(json, "length", layer.length) && read_size(json, "width", layer.width) &&
               read_color(json, layer);
    }
    return read_image(json, "image", images, layer) && fits_display(images[layer.image]) &&
           read_position(json, "pivot_x", layer.pivot_x) && read_position(json, "pivot_y", layer.pivot_y);
}

bool read_layer(const cJSON *json, const std::vector<FaceImage> &images, FaceLayer &layer) {
    constexpr std::pair<std::string_view, Type> kNames[] = {
        {"image", Type::Image},       {"animation", Type::Animation}, {"ticks", Type::Ticks},
        {"numerals", Type::Numerals}, {"hand", Type::Hand},           {"circle", Type::Circle},
        {"text", Type::Text},         {"digits", Type::Digits},       {"notes", Type::Notes}};
    const cJSON *type = get(json, "type");
    if (!cJSON_IsString(type)) return false;
    const auto name =
        std::ranges::find(kNames, std::string_view(type->valuestring), &std::pair<std::string_view, Type>::first);
    if (name == std::end(kNames)) return false;
    layer.type = name->second;

    for (const auto &[position, value] : {std::pair("x", &layer.x), std::pair("y", &layer.y)}) {
        if (get(json, position) && !read_position(json, position, *value)) return false;
    }
    switch (layer.type) {
        case Type::Image: return read_image(json, "image", images, layer) && fits_display(images[layer.image]);
        case Type::Animation: return read_animation(json, images, layer);
        case Type::Ticks:
            return read_number(json, "count", 1, 360, layer.count) && read_size(json, "radius", layer.radius) &&
                   read_size(json, "length", layer.length) && read_size(json, "width", layer.width) &&
                   read_color(json, layer);
        case Type::Numerals:
            return read_size(json, "radius", layer.radius) && read_font(json, layer) && read_color(json, layer);
        case Type::Hand: return read_hand(json, images, layer);
        case Type::Circle: return read_size(json, "radius", layer.radius) && read_color(json, layer);
        case Type::Text:
            return read_shows(json, {Shows::Time, Shows::Date, Shows::Hour, Shows::Minute, Shows::Second}, layer) &&
                   read_font(json, layer) && read_color(json, layer) &&
                   (layer.shows != Shows::Date || layer.font == 24);
        case Type::Digits:
            return read_shows(json, {Shows::Time, Shows::Hour, Shows::Minute, Shows::Second}, layer) &&
                   read_image(json, "image", images, layer) && images[layer.image].width % kDigitCells == 0;
        case Type::Notes: return read_size(json, "width", layer.width);
    }
    return false;
}

bool read_images(const cJSON *json, const Source &file, std::size_t images_at, std::vector<FaceImage> &images) {
    const cJSON *list = get(json, "images");
    if (!list) return true;
    if (!cJSON_IsArray(list)) return false;
    const int space = static_cast<int>(file.size() - images_at);
    const cJSON *entry;
    cJSON_ArrayForEach(entry, list) {
        int offset, size;
        if (!read_number(entry, "offset", 0, space, offset) || !read_number(entry, "size", 1, space - offset, size)) {
            return false;
        }
        const auto image = read_image_header(file, images_at + offset, size);
        if (!image || image->width < 1 || image->width > kLongestStrip || image->height < 1 ||
            image->height > kDisplaySize) {
            return false;
        }
        images.push_back(*image);
    }
    return true;
}

bool read_layers(const cJSON *json, FaceDescription &face) {
    const cJSON *list = get(json, "layers");
    if (!cJSON_IsArray(list) || cJSON_GetArraySize(list) > kMostLayers) return false;
    const cJSON *entry;
    cJSON_ArrayForEach(entry, list) {
        FaceLayer layer = {};
        if (!read_layer(entry, face.images, layer)) return false;
        face.layers.push_back(layer);
    }
    return std::ranges::count(face.layers, Type::Animation, &FaceLayer::type) <= 1;
}

// Every layer keeps its own decoded image.
bool fits_memory(const FaceDescription &face) {
    std::size_t bytes = 0;
    for (const FaceLayer &layer : face.layers) {
        if (layer.image < 0 || layer.type == Type::Animation) continue;
        const FaceImage &image = face.images[layer.image];
        bytes += static_cast<std::size_t>(image.width) * image.height * (image.is_png ? 4 : 2);
    }
    return bytes <= kMostDecodedBytes;
}

bool read_description(const cJSON *json, const Source &file, std::size_t images_at, FaceDescription &face) {
    const cJSON *name = get(json, "name");
    if (!cJSON_IsString(name)) return false;
    face.name = name->valuestring;
    const auto length = count_characters(face.name);
    return length && *length <= kLongestName && read_images(json, file, images_at, face.images) &&
           read_layers(json, face) && fits_memory(face);
}

std::optional<std::size_t> read_header(const Source &file, std::size_t total) {
    std::array<std::uint8_t, kMagic.size()> magic;
    if (!file.read(0, magic) ||
        !std::ranges::equal(magic, kMagic, {}, {}, [](char c) { return static_cast<std::uint8_t>(c); })) {
        return std::nullopt;
    }
    const auto length = file.read_number(kDescriptionSizeAt);
    if (total < kDescriptionAt || file.read_number(kSizeAt) != total || !length || !*length ||
        *length > kLongestDescription || *length > total - kDescriptionAt) {
        return std::nullopt;
    }
    return *length;
}

}  // namespace

std::optional<FaceDescription> read_face(const Source &file) {
    const auto description_size = read_header(file, file.size());
    if (!description_size) return std::nullopt;
    std::vector<std::uint8_t> text(*description_size);
    if (!file.read(kDescriptionAt, text) || !has_right_crc(file)) return std::nullopt;

    const std::string_view description(reinterpret_cast<const char *>(text.data()), text.size());
    if (!may_be_json_object(description)) return std::nullopt;
    const std::unique_ptr<cJSON, void (*)(cJSON *)> json(cJSON_ParseWithLength(description.data(), description.size()),
                                                         cJSON_Delete);
    FaceDescription face;
    if (!cJSON_IsObject(json.get()) || !read_description(json.get(), file, kDescriptionAt + text.size(), face)) {
        return std::nullopt;
    }
    return face;
}

bool may_be_face(std::string_view start, std::size_t size) {
    const std::span bytes(reinterpret_cast<const std::uint8_t *>(start.data()), start.size());
    return read_header(MemorySource(bytes), size).has_value();
}

Bytes make_face(std::string_view description) {
    Bytes file(kDescriptionAt + description.size());
    if (file.empty()) return file;
    const auto bytes = file.span();
    const auto put_number = [&](std::size_t at, std::uint32_t value) {
        for (int i = 0; i < 4; ++i) bytes[at + i] = value >> 8 * i;
    };
    std::memcpy(bytes.data(), kMagic.data(), kMagic.size());
    put_number(kSizeAt, bytes.size());
    put_number(kDescriptionSizeAt, description.size());
    std::memcpy(&bytes[kDescriptionAt], description.data(), description.size());
    Crc crc;
    crc.add(bytes.subspan(kDescriptionSizeAt));
    put_number(kCrcAt, crc.get());
    return file;
}

}  // namespace netbell
