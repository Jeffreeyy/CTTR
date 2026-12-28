#pragma once
#include "view.hpp"
#include <algorithm>

namespace cttr::movie {
// SLUS-21191 RenderStrategyBink (0x4597b0, 0x459b08) centers each
// 640-wide movie on the 448-line display and draws six 256x256 textures.
// The story films occupy 336 lines. The logos and short clips use all 448.
// The decoder compares the frame count and current frame at 0x458ce0.
// Follow the clip itself so skipping, loading a state and pacing do not
// change the transition from the mountain to the mark on black.
inline std::atomic<unsigned> mountainFrame{};
inline void playback(unsigned total,unsigned frame) {
    mountainFrame.store(total==410 ? frame : 0,std::memory_order_relaxed);
}
struct Fit {
    float x,y,offset;
};
inline Fit fit(int lines,float expansion,unsigned frame=0) {
    // The final tile is only half populated. Leave a one-texel guard
    // on either side so bilinear filtering never mixes in its padding.
    float zoom=std::max(expansion*(640.f/638.f),448.f/lines);
    if (lines==448 && frame>201 && frame<251) {
        // Ease out while the circular logo is on plain black. Return
        // to full bleed before the particle wipe enters from the left.
        const float u=std::min({1.f,(frame-201)/16.f,(251-frame)/17.f});
        zoom+=(std::min(1.34f,expansion)-zoom)*u*u*(3.f-2.f*u);
    }
    // Keep the upper third (the eye line in the story shots) in view.
    const float offset=lines==336 ? (lines*zoom-448.f)/6.f : 0.f;
    return {zoom/expansion,zoom,offset};
}

// Tiles may arrive on separate fields. Transform each draw immediately,
// independently of the order in which the display pages are flipped.
inline int submitted=0;
inline Fit current{};

// Match the complete rectangle of a tile, including the short final row
// and column. Snap shared edges before scaling so adjacent draws agree
// to the same 1/16-pixel GS coordinate.
template<class Vertex>
inline int layoutTile(Vertex* vertices, unsigned count, int left, int top,
                       float expansion) {
    if ((count!=6 && count!=4) || vertices[0].XYZ.Z!=0xf423be || vertices[0].RGBAQ.Q!=1.f) return 0;
    int x0=65535,y0=65535,x1=0,y1=0;
    for (unsigned i=0;i<count;++i) {
        const auto& p=vertices[i].XYZ;
        if (p.Z!=vertices[0].XYZ.Z || vertices[i].RGBAQ.Q!=vertices[0].RGBAQ.Q) return 0;
        x0=std::min(x0,int(p.X)-left);
        x1=std::max(x1,int(p.X)-left);
        y0=std::min(y0,int(p.Y)-top);
        y1=std::max(y1,int(p.Y)-top);
    }
    const auto nearPixel=[](int fixed,int px){return std::abs(fixed-16*px)<=16;};
    const int column=(x0+128*16)/(256*16);
    if (column<0 || column>2 || !nearPixel(x0,column*256) ||
        !nearPixel(x1,std::min(640,(column+1)*256))) return 0;
    // The guest uses a bottom-left origin for the movie quad positions.
    // Match either Y direction before changing any vertices.
    for (int lines : {448,336}) {
        const int start=(448-lines)/2, end=start+lines;
        for (int seam : {end-256,start+256}) {
            const bool upper=nearPixel(y0,start) && nearPixel(y1,seam);
            if (!upper && !(nearPixel(y0,seam) && nearPixel(y1,end))) continue;
            unsigned corners=0;
            for (unsigned i=0;i<count;++i) {
                const auto& p=vertices[i].XYZ;
                const int x=int(p.X)-left,y=int(p.Y)-top;
                if ((x!=x0 && x!=x1) || (y!=y0 && y!=y1)) return 0;
                corners|=1u<<((x==x1)+2*(y==y1));
            }
            if (corners!=15) return 0;
            // Latch the same transform for all six tiles, even if a
            // resize or a decoder tick occurs between rows.
            if ((column==0 && upper) || current.x==0)
                current=fit(lines,expansion,mountainFrame.load(std::memory_order_relaxed));
            const Fit scale=current;
            for (unsigned i=0;i<count;++i) {
                auto& p=vertices[i].XYZ;
                const int x=std::min(640,(column+(int(p.X)-left==x1))*256);
                const int y=upper ? (int(p.Y)-top==y0 ? start:seam) : (int(p.Y)-top==y0 ? seam:end);
                // A very tall or thin window can put a corner beyond
                // GS fixed-point range. Clip its texture coordinate too.
                const auto place=[](float pos,float factor,float& uv) {
                    float clipped=std::clamp(pos,0.f,65535.f);
                    uv+=(clipped-pos)/(16*256*factor);
                    return unsigned(clipped+.5f);
                };
                p.X=place(left+320*16+(x-320)*16*scale.x,scale.x,vertices[i].ST.S);
                p.Y=place(top+224*16+((y-224)*scale.y+scale.offset)*16,scale.y,vertices[i].ST.T);
            }
            return lines;
        }
    }
    return 0;
}
}
