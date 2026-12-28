#pragma once
#include "pose.hpp"
#include "title_prompt.hpp"
#include "orbit.hpp"
#include "prompts.hpp"
#include "movie.hpp"
#include <cmath>

namespace cttr {
// The front end sets its lens directly, bypassing the world camera.
// Adjust only the device arguments, leaving the animated lens untouched.
inline void frontLens(const unsigned char* ram, unsigned farPlane, unsigned& fov, unsigned& aspect) {
    const bool loaded=title::loaded(ram);
    frontEnd.store(loaded,std::memory_order_relaxed);
    if (!loaded || std::bit_cast<float>(farPlane)!=1000.f) return;
    const float factor=view().expansion();
    if (factor==1.f) return;
    aspect=std::bit_cast<unsigned>(std::bit_cast<float>(aspect)*factor);
    if (factor>1.f)
        fov=std::bit_cast<unsigned>(2.f*std::atan(std::tan(.5f*std::bit_cast<float>(fov))*factor));
}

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

// The alternate camera at 0x2d9808 skips the first aspect setter above.
// Its combined lens/aspect call takes the authored ratio in f13, then
// reapplies the vertical field of view using that ratio.
inline unsigned cameraAspect(unsigned original) {
    const float factor=view().expansion();
    if (factor==1.f) return original;
    return std::bit_cast<unsigned>(std::bit_cast<float>(original)*factor);
}
}
