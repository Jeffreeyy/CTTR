#pragma once
#include "pose.hpp"
#include "orbit.hpp"
#include "prompts.hpp"

namespace cttr {
// SLUS-21191 uses the same numerator for two camera objects. Multiplying
// both aspect setters leaves the original vertical FOV and viewport divisor
// intact. This runs before the game constructs visibility and draw lists.
inline unsigned camera(unsigned pc, unsigned object, unsigned viewport) {
    if (captureCamera()) cameraOwner=object;
    const auto& v = view();
    if (v.trace)
        std::fprintf(stderr,"[cam] site=%x camera=%x viewport=%g expansion=%g\n",
                     pc,object,std::bit_cast<float>(viewport),v.expansion());
    return std::bit_cast<unsigned>(v.expansion());
}
}
