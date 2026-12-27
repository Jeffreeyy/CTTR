#pragma once
#include "view.hpp"
#include "pc_input.hpp"

namespace cttr {
// One decision per merge, shared by deinterlacing, the resolve and presentation.
// A refresh can contain only a HUD, a repeated picture, or no depth writes.
// None of these by itself is evidence of a change to an authored 4:3 screen.
inline bool beginPresentation(bool idle, bool halfFrame, bool interlaced, int field) {
    static unsigned flatFrames=0;
    const bool submitted=worldSubmitted;
    worldSubmitted=false;
    const auto level=input::current.load(std::memory_order_relaxed);
    if (submitted) {
        scene=true;
        flatFrames=0;
    } else if (scene && level!=input::Mode::menus) {
        flatFrames=0;
    } else if (scene && !idle && ++flatFrames>=8) {
        scene=false;
    }
    const bool wide=scene && view().width;
    if (view().trace)
        std::fprintf(stderr,"[projection] wide=%d world=%d level=%d idle=%d half=%d interlace=%d field=%d\n",
            int(wide),int(submitted),int(level),int(idle),int(halfFrame),int(interlaced),field);
    // Framebuffer mode already supplies both scanline parities. Blending
    // adjacent fields here would mix two different camera positions.
    return wide && !halfFrame;
}
}
