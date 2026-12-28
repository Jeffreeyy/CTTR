#pragma once
#include "view.hpp"
#include "pc_input.hpp"

namespace cttr {
// A+D write to SCISSOR_2. The clash phase begins while the rear camera
// is still active, before the game switches to its vehicle close-up.
template<class Quad>
inline bool clashScissor(const Quad& q) {
    return q.half[1]==0x41 && q.half[0]==(639ull<<16 | 895ull<<48);
}

// The clash cutaway downsamples the already rendered scene to 320x224,
// shuffles its channels between two scratch targets, then composites it
// back over the road. Only these sprites use the double-height scissor.
// Keep the full-resolution scene and subsequent vehicle / particle draws.
template<class Context,class Primitive>
inline bool clashBlur(const Context& ctx,const Primitive& prim) {
    const auto& clip=ctx.scissor.in;
    if (clip.w!=896 || clip.z!=640 || clip.x || clip.y || ctx.XYOFFSET.OFX || ctx.XYOFFSET.OFY ||
        !prim.TME || !prim.FST || !view().width || input::current.load(std::memory_order_relaxed)!=input::Mode::race)
        return false;
    const unsigned dst=ctx.FRAME.FBP, src=ctx.TEX0.TBP0;
    return ((ctx.FRAME.FBW==5 && (dst==0x176 || dst==0x19a)) ||
            (ctx.FRAME.FBW==10 && dst==0x46)) &&
           (src==0x8c0 || src==0x2ec0 || src==0x3340);
}
}
