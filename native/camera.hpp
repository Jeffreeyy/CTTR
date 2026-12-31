#pragma once
#include "pose.hpp"
#include "../player/host/race.hpp"
#include "title_prompt.hpp"
#include "orbit.hpp"
#include "prompts.hpp"
#include "pause_sound.hpp"
#include "vendor.hpp"
#include "scene_animation.hpp"
#include "scene_hud.hpp"
#include "guest.hpp"
#include "movie.hpp"
#include <cmath>

namespace cttr {
// EE thread only. The paused update list (Driving Games, Level Selection)
// can redraw the entire park several times between two video interrupts.
// Only pace that list after it has set up a world camera in this field.
inline std::uint64_t cameraField=UINT64_MAX;

inline float lensExpansion(const View& v) {
    return online::game ? online::raceAspect*.75f : v.expansion();
}

// Read the US engine's distances at the point of use. Keep the saved
// manager state, mirror far plane, projection and depth precision intact.
inline unsigned raceDistance(unsigned bits) {
    const auto distance=std::bit_cast<float>(bits);
    if (!input::driving(input::current.load(std::memory_order_relaxed)) ||
        !(distance>=25 && distance<1600)) return bits;
    return std::bit_cast<unsigned>(1600.f);
}

// The stock vehicle contact mesh extrudes ten units along the light,
// reaching the track below a jump and stretching across banks. Shorten
// the extrusion before clipping so both caps and all sides stay closed.
inline unsigned contactDepth(unsigned bits,unsigned mesh) {
    if (mesh!=0x57d270 || bits!=std::bit_cast<unsigned>(10.f) ||
        !input::driving(input::current.load(std::memory_order_relaxed))) return bits;
    return std::bit_cast<unsigned>(1.5f);
}

// The front end sets its lens directly, bypassing the world camera.
// Adjust only the device arguments, leaving the animated lens untouched.
inline void frontLens(const unsigned char* ram, unsigned farPlane, unsigned& fov, unsigned& aspect) {
    const bool loaded=title::loaded(ram);
    frontEnd.store(loaded,std::memory_order_relaxed);
    if (!loaded || std::bit_cast<float>(farPlane)!=1000.f) return;
    const float factor=lensExpansion(view());
    if (factor==1.f) return;
    aspect=std::bit_cast<unsigned>(std::bit_cast<float>(aspect)*factor);
    if (factor>1.f)
        fov=std::bit_cast<unsigned>(2.f*std::atan(std::tan(.5f*std::bit_cast<float>(fov))*factor));
}

// SLUS-21191 has already stored the projection at camera+0x28/2c here.
// The remaining angles feed only the four visibility planes. Leave a
// margin around the reflected lens for objects crossing the glass edge.
inline void mirrorVisibility(unsigned& horizontal, unsigned& halfVertical) {
    const float h=std::bit_cast<float>(horizontal), v=std::bit_cast<float>(halfVertical);
    // The rear camera alone uses a negative horizontal FOV (~-90 degrees)
    // with an upright, narrow vertical FOV (~28 degrees).
    if (!(h< -1.5f && h> -1.65f && v>.22f && v<.27f) || !view().width) return;
    constexpr float margin=1.25f;
    horizontal=std::bit_cast<unsigned>(2.f*std::atan(margin*std::tan(h*.5f)));
    halfVertical=std::bit_cast<unsigned>(std::atan(margin*std::tan(v)));
}

inline bool waitForMenuField(cttr::machine::Cpu& c,const unsigned char* ram) {
    // SLUS-21191. Only pace the main loop, never the loading dispatcher.
    const unsigned list=c.r[4].w[0];
    if (c.r[31].w[0]!=0x1d2670 || !list || list>cttr::machine::kRamSize-4) return false;
    unsigned running;
    std::memcpy(&running,ram+list,4);
    // The title and front-end menus use the running list without a
    // world camera. They can otherwise redraw 15-16 times per field.
    // The Start widget stays loaded while navigating these menus.
    static std::uint64_t lastTitle=UINT64_MAX;
    if (running && (running!=1 || input::current.load(std::memory_order_relaxed)!=input::Mode::menus ||
                    !title::loaded(ram))) return false;
    const auto last=running ? lastTitle : cameraField;
    while (last==cttr::machine::frame_count()) {
        // Yield only the remaining EE slice. Timers, audio, input and
        // other threads must run even when the scene is suspended.
        if (c.budget>0) c.budget=0;
        if (cttr::machine::preempt(c)) return true;
    }
    // Mark the update only once it can run. An interrupt above re-enters
    // this hook at the same guest PC.
    if (running) lastTitle=cttr::machine::frame_count();
    return false;
}

// SLUS-21191 uses the same numerator for two camera objects. Multiplying
// both aspect setters leaves the original vertical FOV and viewport divisor
// intact. This runs before the game constructs visibility and draw lists.
inline unsigned camera(unsigned pc, unsigned object, unsigned viewport) {
    cameraField=cttr::machine::frame_count();
    if (captureCamera()) {
        const unsigned panel=online::game && std::bit_cast<float>(viewport)==.5f ?
            (online::game->host?1u:2u) : 0u;
        cameraSelection.submit(object,panel,cameraField);
    }
    const auto& v = view();
    const float factor=lensExpansion(v);
    if (v.trace)
        std::fprintf(stderr,"[cam] site=%x camera=%x viewport=%g expansion=%g\n",
                     pc,object,std::bit_cast<float>(viewport),factor);
    return std::bit_cast<unsigned>(factor);
}

// The alternate camera at 0x2d9808 skips the first aspect setter above.
// Its combined lens/aspect call takes the authored ratio in f13, then
// reapplies the vertical field of view using that ratio.
inline unsigned cameraAspect(unsigned original) {
    const float factor=lensExpansion(view());
    if (factor==1.f) return original;
    return std::bit_cast<unsigned>(std::bit_cast<float>(original)*factor);
}
}
