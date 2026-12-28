#pragma once

#include "faces/clock_face.h"

namespace netbell {

// One entry of "layers" in the description of a face
class ClockFace::Layer {
public:
    virtual ~Layer() = default;
    virtual void update(const FaceData &) {}
};

// Draws the layer on top of the parent. Whoever deletes it has to delete the parent first.
std::unique_ptr<ClockFace::Layer> make_layer(lv_obj_t *parent, const Face &face, const FaceLayer &layer);

}  // namespace netbell
