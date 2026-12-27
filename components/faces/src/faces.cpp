#include "faces/clock_face.h"

namespace netbell {

// Every face has its own source file, which instantiates this for its class.
template <class Face>
std::unique_ptr<ClockFace> make_face();

// The first one is the default.
constexpr FaceEntry kFaces[] = {
    {"analog", "アナログ", make_face<class AnalogFace>},
    {"digital", "デジタル", make_face<class DigitalFace>},
};

std::span<const FaceEntry> faces() { return kFaces; }

}  // namespace netbell
