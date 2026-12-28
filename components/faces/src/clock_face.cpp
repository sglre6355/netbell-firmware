#include "faces/clock_face.h"

#include <utility>

#include "layers.h"

namespace netbell {

ClockFace::ClockFace(lv_obj_t *parent, std::shared_ptr<const Face> face)
    : face_(std::move(face)), ground_(lv_obj_create(parent)) {
    lv_obj_remove_style_all(ground_);
    lv_obj_set_size(ground_, kDisplaySize, kDisplaySize);
    for (const FaceLayer &layer : face_->description.layers) layers_.push_back(make_layer(ground_, *face_, layer));
}

ClockFace::~ClockFace() { lv_obj_delete(ground_); }

void ClockFace::update(const FaceData &data) {
    for (const auto &layer : layers_) layer->update(data);
}

}  // namespace netbell
