#pragma once
#include "view.hpp"
#include "live.hpp"

namespace cttr {
// SLUS-21191 draws the race UI and hub radar on distinct constant Z/Q
// planes. Transform before vertex tracing so bounds and dirty rects agree.
template<class Vertex>
inline void layout(Vertex* vertices, unsigned count, int left, int top) {
    const auto& v = view();
    const float scale=live::hudScale(v.hud);
    if (!count || (!v.width && scale == 1.f)) return;
    const unsigned z = vertices[0].XYZ.Z;
    const float q = vertices[0].RGBAQ.Q;
    // Coin and crystal icons spin in local HUD coordinates. Match their
    // depth range as a batch and apply the same horizontal scale as text.
    const bool icon=q==1.f && z>=0xe00000 && z<0xf40000;
    if (!icon && !((z == 0x2edb03 && q == 2.f) || (z == 0xf4240f && q == 1.f))) return;
    for (unsigned i=1; i<count; ++i) {
        const auto depth=vertices[i].XYZ.Z;
        if (vertices[i].RGBAQ.Q != q || (icon ? depth<0xe00000 || depth>=0xf40000 : depth!=z)) return;
    }
    const int cx=left+320*16, cy=top+224*16;
    const float sx=scale/v.expansion();
    for (unsigned i=0; i<count; ++i) {
        auto& p=vertices[i].XYZ;
        p.X=static_cast<unsigned>(cx+(int(p.X)-cx)*sx+.5f);
        p.Y=static_cast<unsigned>(cy+(int(p.Y)-cy)*scale+.5f);
    }
    if (v.trace) std::fprintf(stderr,"[hud] z=%x vertices=%u x=%g y=%g\n",z,count,sx,scale);
}
}
