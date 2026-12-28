#pragma once
#include "view.hpp"
#include "movie.hpp"
#include "pc_input.hpp"

namespace cttr {
// A HUD-only or repeated refresh can still be part of a 3D scene. Keep
// the scene filters stable without changing the enclosing output aspect.
inline bool beginPresentation(bool idle, bool halfFrame, bool interlaced, int field, int movieLines=0) {
    static unsigned flatFrames=0;
    const bool submitted=worldSubmitted;
    worldSubmitted=false;
    const auto level=input::current.load(std::memory_order_relaxed);
    if (movieLines) {
        scene=false;
        flatFrames=0;
    } else if (submitted) {
        scene=true;
        flatFrames=0;
    } else if (scene && level!=input::Mode::menus) {
        flatFrames=0;
    } else if (scene && !idle && ++flatFrames>=8) {
        scene=false;
    }
    if (view().trace)
        std::fprintf(stderr,"[projection] wide=%d world=%d level=%d idle=%d half=%d interlace=%d field=%d movie=%d\n",
            int(view().wide()),int(submitted),int(level),int(idle),int(halfFrame),int(interlaced),field,movieLines);
    // Framebuffer mode already supplies both scanline parities. Blending
    // adjacent fields here would mix two different camera positions.
    return view().width && (scene || movieLines) && !halfFrame;
}
}
