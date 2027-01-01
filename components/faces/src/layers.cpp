#include "layers.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <optional>
#include <utility>

#include "face_info.h"
#include "fonts/fonts.h"
#include "picture.h"

namespace netbell {
namespace {

using Layer = ClockFace::Layer;
using Shows = FaceLayer::Shows;

struct Offset {
    int x, y;
};

// From the centre to this part of a full turn, which starts at the top and goes clockwise
Offset on_circle(double turn, int radius) {
    const double angle = 2 * std::numbers::pi * turn;
    return {static_cast<int>(std::lround(radius * std::sin(angle))),
            static_cast<int>(std::lround(-radius * std::cos(angle)))};
}

const lv_font_t *font_of(int height) {
    return height == 120 ? &font_digits_120 : height == 40 ? &font_digits_40 : &font_ja_24;
}

std::string two_digits(int number) { return (number < 10 ? "0" : "") + std::to_string(number); }

std::string text_of(Shows shows, const std::optional<std::tm> &now) {
    if (!now) return "";
    switch (shows) {
        case Shows::Time: return time_text(*now);
        case Shows::Date: return date_text(*now);
        case Shows::Hour: return std::to_string(now->tm_hour);
        case Shows::Minute: return two_digits(now->tm_min);
        case Shows::Second: return two_digits(now->tm_sec);
    }
    return "";
}

double turn_of(Shows hand, const std::tm &now) {
    const double minutes = now.tm_min + now.tm_sec / 60.0;
    if (hand == Shows::Hour) return (now.tm_hour % 12 + minutes / 60) / 12;
    if (hand == Shows::Minute) return minutes / 60;
    return now.tm_sec / 60.0;
}

void place(lv_obj_t *widget, const FaceLayer &layer, Offset offset = {0, 0}) {
    lv_obj_align(widget, LV_ALIGN_CENTER, layer.x + offset.x - kDisplaySize / 2, layer.y + offset.y - kDisplaySize / 2);
}

lv_obj_t *make_label(lv_obj_t *parent, const FaceLayer &layer, const char *text) {
    lv_obj_t *label = lv_label_create(parent);
    lv_label_set_text(label, text);
    lv_obj_set_style_text_font(label, font_of(layer.font), 0);
    lv_obj_set_style_text_color(label, lv_color_hex(layer.color), 0);
    return label;
}

// --- Layers that never change ---

class StillLayer : public Layer {
public:
    StillLayer(lv_obj_t *parent, const Face &face, const FaceLayer &layer)
        : picture_(decode(face, face.description.images[layer.image])) {
        if (!picture_) return;
        lv_obj_t *image = lv_image_create(parent);
        lv_image_set_src(image, picture_.get());
        place(image, layer);
    }

private:
    const Picture picture_;
};

void draw_ticks(lv_event_t *event) {
    const FaceLayer &layer = *static_cast<const FaceLayer *>(lv_event_get_user_data(event));
    lv_area_t area;
    lv_obj_get_coords(lv_event_get_target_obj(event), &area);
    lv_draw_line_dsc_t line;
    lv_draw_line_dsc_init(&line);
    line.color = lv_color_hex(layer.color);
    line.width = layer.width;
    for (int i = 0; i < layer.count; ++i) {
        const double turn = static_cast<double>(i) / layer.count;
        const Offset outer = on_circle(turn, layer.radius);
        const Offset inner = on_circle(turn, std::max(0, layer.radius - layer.length));
        line.p1.x = area.x1 + layer.radius + outer.x;
        line.p1.y = area.y1 + layer.radius + outer.y;
        line.p2.x = area.x1 + layer.radius + inner.x;
        line.p2.y = area.y1 + layer.radius + inner.y;
        lv_draw_line(lv_event_get_layer(event), &line);
    }
}

void make_ticks(lv_obj_t *parent, const FaceLayer &layer) {
    lv_obj_t *ticks = lv_obj_create(parent);
    lv_obj_remove_style_all(ticks);
    lv_obj_set_size(ticks, 2 * layer.radius, 2 * layer.radius);
    place(ticks, layer);
    lv_obj_add_event_cb(ticks, draw_ticks, LV_EVENT_DRAW_MAIN, const_cast<FaceLayer *>(&layer));
}

void make_numerals(lv_obj_t *parent, const FaceLayer &layer) {
    for (int hour = 1; hour <= 12; ++hour) {
        place(make_label(parent, layer, std::to_string(hour).c_str()), layer, on_circle(hour / 12.0, layer.radius));
    }
}

void make_circle(lv_obj_t *parent, const FaceLayer &layer) {
    lv_obj_t *circle = lv_obj_create(parent);
    lv_obj_remove_style_all(circle);
    lv_obj_set_size(circle, 2 * layer.radius, 2 * layer.radius);
    lv_obj_set_style_radius(circle, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(circle, lv_color_hex(layer.color), 0);
    lv_obj_set_style_bg_opa(circle, LV_OPA_COVER, 0);
    place(circle, layer);
}

// --- Layers that do ---

class AnimationLayer : public Layer {
public:
    AnimationLayer(lv_obj_t *parent, const Face &face, const FaceLayer &layer)
        : face_(face), layer_(layer), picture_(decode(face, face.description.images[layer.image])) {
        if (!picture_) return;
        image_ = lv_image_create(parent);
        lv_image_set_src(image_, picture_.get());
        place(image_, layer);
        const auto show_next = [](lv_timer_t *timer) {
            static_cast<AnimationLayer *>(lv_timer_get_user_data(timer))->show_next();
        };
        timer_ = lv_timer_create(show_next, 1000 / layer.fps, this);
    }
    ~AnimationLayer() override {
        if (timer_) lv_timer_delete(timer_);
    }

private:
    // The time decides which image is next, so images are left out when drawing takes too long.
    void show_next() {
        const std::uint64_t passed = lv_tick_elaps(start_);
        const int index = static_cast<int>(passed * layer_.fps / 1000 % layer_.count);
        if (index == shown_) return;
        shown_ = index;
        const FaceImage &image = face_.description.images[layer_.image + index];
        if (decode_jpeg(face_.data(image), *picture_)) lv_obj_invalidate(image_);
    }

    const Face &face_;
    const FaceLayer &layer_;
    const Picture picture_;
    lv_obj_t *image_ = nullptr;
    lv_timer_t *timer_ = nullptr;
    const std::uint32_t start_ = lv_tick_get();
    int shown_ = 0;
};

class LineHand : public Layer {
public:
    LineHand(lv_obj_t *parent, const FaceLayer &layer) : layer_(layer), line_(lv_line_create(parent)) {
        lv_obj_set_style_line_width(line_, layer.width, 0);
        lv_obj_set_style_line_color(line_, lv_color_hex(layer.color), 0);
        lv_obj_set_style_line_rounded(line_, true, 0);
    }

    // The widget is only as large as the line, because all of it is drawn again after a change.
    void update(const FaceData &data) override {
        lv_obj_set_hidden(line_, !data.now);
        if (!data.now) return;
        const Offset end = on_circle(turn_of(layer_.shows, *data.now), layer_.length);
        const Offset corner = {std::min(end.x, 0), std::min(end.y, 0)};
        const std::array<lv_point_precise_t, 2> points = {
            lv_point_precise_t{static_cast<lv_value_precise_t>(-corner.x), static_cast<lv_value_precise_t>(-corner.y)},
            lv_point_precise_t{static_cast<lv_value_precise_t>(end.x - corner.x),
                               static_cast<lv_value_precise_t>(end.y - corner.y)}};
        const auto same = [](const auto &a, const auto &b) { return a.x == b.x && a.y == b.y; };
        if (is_shown_ && std::ranges::equal(points, points_, same)) return;
        is_shown_ = true;
        points_ = points;
        lv_line_set_points_mutable(line_, points_.data(), points_.size());
        lv_obj_set_pos(line_, layer_.x + corner.x, layer_.y + corner.y);
    }

private:
    const FaceLayer &layer_;
    lv_obj_t *const line_;
    std::array<lv_point_precise_t, 2> points_ = {};
    bool is_shown_ = false;
};

class ImageHand : public Layer {
public:
    ImageHand(lv_obj_t *parent, const Face &face, const FaceLayer &layer)
        : layer_(layer), picture_(decode(face, face.description.images[layer.image])) {
        if (!picture_) return;
        image_ = lv_image_create(parent);
        lv_image_set_src(image_, picture_.get());
        lv_image_set_pivot(image_, layer.pivot_x, layer.pivot_y);
        lv_obj_set_pos(image_, layer.x - layer.pivot_x, layer.y - layer.pivot_y);
    }

    void update(const FaceData &data) override {
        if (!image_) return;
        lv_obj_set_hidden(image_, !data.now);
        if (data.now) lv_image_set_rotation(image_, std::lround(turn_of(layer_.shows, *data.now) * 3600));
    }

private:
    const FaceLayer &layer_;
    const Picture picture_;
    lv_obj_t *image_ = nullptr;
};

class TextLayer : public Layer {
public:
    TextLayer(lv_obj_t *parent, const FaceLayer &layer) : layer_(layer), label_(make_label(parent, layer, "")) {
        place(label_, layer);
    }

    void update(const FaceData &data) override {
        const std::string text = text_of(layer_.shows, data.now);
        if (text != lv_label_get_text(label_)) lv_label_set_text(label_, text.c_str());
    }

private:
    const FaceLayer &layer_;
    lv_obj_t *const label_;
};

class DigitsLayer : public Layer {
public:
    DigitsLayer(lv_obj_t *parent, const Face &face, const FaceLayer &layer) : layer_(layer) {
        const Picture strip = decode(face, face.description.images[layer.image]);
        if (!strip || !cut(*strip)) return;
        for (lv_obj_t *&place : places_) {
            place = lv_image_create(parent);
            lv_obj_set_hidden(place, true);
        }
        works_ = true;
    }

    void update(const FaceData &data) override {
        const std::string text = text_of(layer_.shows, data.now);
        if (!works_ || text == shown_) return;
        shown_ = text;
        const int cell = static_cast<int>(cells_[0]->header.w);
        const int left = layer_.x - static_cast<int>(text.size()) * cell / 2;
        const int top = layer_.y - static_cast<int>(cells_[0]->header.h) / 2;
        for (std::size_t i = 0; i < places_.size(); ++i) {
            lv_obj_set_hidden(places_[i], i >= text.size());
            if (i >= text.size()) continue;
            lv_image_set_src(places_[i], cells_[text[i] == ':' ? 10 : text[i] - '0'].get());
            lv_obj_set_pos(places_[i], left + static_cast<int>(i) * cell, top);
        }
    }

private:
    static constexpr int kLongestText = 5;  // such as 12:34

    bool cut(const lv_draw_buf_t &strip) {
        const int width = static_cast<int>(strip.header.w / cells_.size());
        const int height = static_cast<int>(strip.header.h);
        for (std::size_t i = 0; i < cells_.size(); ++i) {
            const auto format = static_cast<lv_color_format_t>(strip.header.cf);
            cells_[i] = make_picture(width, height, format);
            if (!cells_[i]) return false;
            const std::size_t line = width * lv_color_format_get_size(format);
            for (int y = 0; y < height; ++y) {
                const auto *from = static_cast<const std::uint8_t *>(lv_draw_buf_goto_xy(&strip, i * width, y));
                std::copy_n(from, line, static_cast<std::uint8_t *>(lv_draw_buf_goto_xy(cells_[i].get(), 0, y)));
            }
        }
        return true;
    }

    const FaceLayer &layer_;
    std::array<Picture, 11> cells_;  // 0 to 9 and the colon
    std::array<lv_obj_t *, kLongestText> places_ = {};
    std::string shown_;
    bool works_ = false;
};

class NotesLayer : public Layer {
public:
    NotesLayer(lv_obj_t *parent, const FaceLayer &layer) : info_(parent, layer.width) {
        lv_obj_align(info_.widget(), LV_ALIGN_TOP_MID, layer.x - kDisplaySize / 2, layer.y);
    }
    void update(const FaceData &data) override { info_.update(data); }

private:
    FaceInfo info_;
};

}  // namespace

std::unique_ptr<Layer> make_layer(lv_obj_t *parent, const Face &face, const FaceLayer &layer) {
    using Type = FaceLayer::Type;
    switch (layer.type) {
        case Type::Image: return std::make_unique<StillLayer>(parent, face, layer);
        case Type::Animation: return std::make_unique<AnimationLayer>(parent, face, layer);
        case Type::Ticks: make_ticks(parent, layer); break;
        case Type::Numerals: make_numerals(parent, layer); break;
        case Type::Circle: make_circle(parent, layer); break;
        case Type::Hand:
            if (layer.image < 0) return std::make_unique<LineHand>(parent, layer);
            return std::make_unique<ImageHand>(parent, face, layer);
        case Type::Text: return std::make_unique<TextLayer>(parent, layer);
        case Type::Digits: return std::make_unique<DigitsLayer>(parent, face, layer);
        case Type::Notes: return std::make_unique<NotesLayer>(parent, layer);
    }
    return std::make_unique<Layer>();
}

}  // namespace netbell
