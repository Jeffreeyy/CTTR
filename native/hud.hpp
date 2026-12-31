#pragma once
#include "view.hpp"
#include "live.hpp"
#include "pc_input.hpp"
#include "prompts.hpp"

namespace cttr {
// The menu camera pans between a rotating signpost and the board with
// the shutters. At wide aspect ratios the parked model can enter the
// opposite margin. Measure the pan on the fixed sky plane and the
// leading draw of the rotating beacon. Use one offset for a whole mesh
// so the sign, posts, gears and lights travel together.
struct MenuPan {
    int shift=0, split=0;
    int beaconShift=0;
    bool beaconReady=false;
    float position=-1;

    static int travel(float expansion,float clearance,float t) {
        const float extra=std::max(0.f,320.f-clearance/expansion);
        return int(std::lround(16.f*extra*t*t*(3.f-2.f*t)));
    }

    template<class Vertex>
    void begin(const Vertex* vertices,unsigned count,float expansion) {
        const bool beacon=beaconReady;
        beaconReady=false;
        position=-1;
        shift=0;
        if (expansion<=1.25f || count<16 || count>32) return;
        const auto& a=vertices[0];
        // SLUS-21191 upper corner of the sky cutout. Its reciprocal
        // depth ranges from the open submenu to the main signpost.
        constexpr float board=.0553232f, post=.0605751f;
        const float q=a.RGBAQ.Q;
        if (!(q>=board-.0001f && q<=post+.0001f &&
              std::abs(a.ST.S/q-.47916f)<=.001f && std::abs(a.ST.T/q-.12272f)<=.001f)) return;
        const float pan=std::clamp((q-board)/(post-board),0.f,1.f);
        position=pan;
        // In the original 640-wide projection the nearest edges sit
        // about 500 and 418 pixels away from center, respectively.
        const float t=std::abs(2.f*pan-1.f);
        if (pan<.5f) shift=beacon ? beaconShift : -travel(expansion,484.f,t);
        else shift=travel(expansion,402.f,t);
        // The frame and post share wood textures. The left edges of
        // their meshes stay on opposite sides of this moving boundary.
        split=int(-560.f*16*(1-pan)/expansion);
    }

    // The beacon rotor is submitted before the sky, then its glass and
    // light after the sign. Use the rotor depth for all three. At the end
    // of a pan the game briefly submits the opposite camera's light.
    template<class Vertex>
    bool beacon(Vertex* vertices,unsigned count,float expansion,bool rotor) {
        if (position<0 || !count) return false;
        const float q=vertices[0].RGBAQ.Q;
        if (!(q>.04f && q<.2f)) return false;
        const bool stale=(position<.22f && q>.11f) || (position>.78f && q<.08f);
        if (!rotor && !stale) return false;
        if (rotor && !beaconReady && !stale) {
            const float t=std::clamp((.087f-q)/.026f,0.f,1.f);
            beaconShift=-travel(expansion,484.f,t);
            beaconReady=true;
        }
        for (unsigned i=0;i<count;++i) {
            auto& x=vertices[i].XYZ.X;
            x=stale ? 0 : std::max(0,int(x)+beaconShift);
        }
        return true;
    }

    template<class Vertex>
    void apply(Vertex* vertices,unsigned count,int left,bool postDetail) const {
        if (!shift || !count || vertices[0].RGBAQ.Q>=1.f) return;
        bool post=postDetail;
        for (unsigned i=0;!post && i<count;++i)
            post=int(vertices[i].XYZ.X)<left+320*16+split;
        if (post!=(shift<0)) return;
        for (unsigned i=0;i<count;++i) {
            auto& x=vertices[i].XYZ.X;
            x=std::clamp(int(x)+shift,0,65535);
        }
    }
};

// The shutters slide out of the original 4:3 view behind the wooden
// frame. Keep that mask on this draw alone so the shutters close at the
// original speed and never detach from the board on a wider display.
template<class Vertex,class Rect>
inline bool shutters(const Vertex* vertices,unsigned count,float expansion,Rect& clip) {
    if (expansion<=1.f || count<60 || count>90) return false;
    const auto& a=vertices[0];
    if (std::abs(a.ST.S)>.00001f || std::abs(a.ST.T-a.RGBAQ.Q)>.00001f ||
        a.RGBAQ.Q<.073f || a.RGBAQ.Q>.080f) return false;
    const int half=int(320.f/expansion+.5f);
    clip.x=320-half;
    clip.z=320+half;
    return true;
}

// The front-end signs are models. The scenery behind them consists of
// finite 512-square painted planes. Let these cover the expanded camera
// uniformly. The foreground paving grows down from the foot of the sign
// so the grass cannot cover the title on a super-ultrawide display.
template<class Vertex>
inline void backdrop(Vertex* vertices,unsigned count,int left,int top,int height,float expansion) {
    if (!count || vertices[0].RGBAQ.Q>=1.f || !frontEnd.load(std::memory_order_relaxed)) return;
    const float zoom=std::max(expansion,1.f/expansion);
    const int cx=left+320*16,cy=top+height*8;
    // The sky mesh has an opening where the menu text has already
    // been drawn. Keep its rim aligned with the sign, including while
    // the animated doors open and close.
    const bool sky=count>=16 && count<=32 && vertices[0].RGBAQ.Q>.04f;
    const bool ground=expansion>1.f && count==8 && vertices[0].XYZ.Y>cy;
    const int pivot=ground ? top+height*13 : cy;
    for (unsigned i=0;i<count;++i) {
        auto& p=vertices[i].XYZ;
        if (sky) {
            const float s=vertices[i].ST.S/vertices[i].RGBAQ.Q;
            const float t=vertices[i].ST.T/vertices[i].RGBAQ.Q;
            if ((std::abs(s-.102f)<.002f || std::abs(s-.479f)<.002f) &&
                (std::abs(t-.123f)<.002f || std::abs(t-.785f)<.002f)) continue;
        }
        p.X=std::clamp(int(cx+(int(p.X)-cx)*zoom+.5f),0,65535);
        p.Y=std::clamp(int(pivot+(int(p.Y)-pivot)*zoom+.5f),0,65535);
    }
}

// A transition, backdrop or cinematic matte uses the same plane as text.
// Check each quad separately. A batch of unrelated icons at opposite
// corners must never be treated as a full-screen overlay.
template<class Vertex>
inline bool fitScreenCover(Vertex* vertices, unsigned count, int left, int top, int height) {
    // The scene fade spans y=4.56..443.38 in the 448-line framebuffer.
    constexpr int tolerance=6*16;
    unsigned edges=0;
    for (unsigned i=0;i<count;++i) {
        const auto& p=vertices[i].XYZ;
        const int x=int(p.X)-left, y=int(p.Y)-top;
        if (x<=tolerance) edges|=1;
        else if (x>=640*16-tolerance) edges|=2;
        else return false;
        if (y<=tolerance || y>=height*16-tolerance) edges|=4;
    }
    if (edges!=7) return false;
    // Close subpixel gaps along the outside edge without pulling
    // overscanned artwork back inside the viewport.
    for (unsigned i=0;i<count;++i) {
        auto& p=vertices[i].XYZ;
        const int x=int(p.X)-left,y=int(p.Y)-top;
        if (x>0 && x<=tolerance) p.X=left;
        if (x<640*16 && x>=640*16-tolerance) p.X=left+640*16;
        if (y>0 && y<=tolerance) p.Y=top;
        if (y<height*16 && y>=height*16-tolerance) p.Y=top+height*16;
    }
    return true;
}

struct HudScale {
    float x,y;
    explicit HudScale(const View& v,bool menu=false) {
        y=(menu ? 1.f : live::hudScale(v.hud))*std::min(1.f,v.expansion());
        x=y/v.expansion();
    }
};

// The two curved fly-over mattes slide in from opposite edges. Each is
// one wide mesh of six or eight quads on the HUD plane, with ~20 pixels
// of horizontal overscan. Leave the entire mesh on the full canvas.
template<class Vertex>
inline bool raceMatte(const Vertex* vertices,unsigned count,int left,int top) {
    if ((count!=36 && count!=48) || !input::driving(input::current.load(std::memory_order_relaxed)))
        return false;
    int x0=65535,x1=0,y0=65535,y1=0;
    for (unsigned i=0;i<count;++i) {
        const auto& v=vertices[i];
        if (v.XYZ.Z!=0x2edb03 || v.RGBAQ.Q!=2.f) return false;
        const int x=int(v.XYZ.X)-left, y=int(v.XYZ.Y)-top;
        x0=std::min(x0,x); x1=std::max(x1,x);
        y0=std::min(y0,y); y1=std::max(y1,y);
    }
    return x0<=-16*16 && x1>=656*16 && (y1<=120*16 || y0>=328*16);
}

// The glass is drawn directly into the scene, once with the world
// XYOFFSET and once with zero offset for the shadow composite. Match
// both scissors and use the same top-center anchor as the bezel.
template<class Vertex,class Rect>
inline bool layoutMirror(Vertex* vertices,unsigned count,int left,int top,Rect& clip) {
    if (clip.x!=192 || clip.y!=33 ||
        !((clip.z==447 && clip.w==90) || (clip.z==448 && clip.w==92))) return false;
    const auto v=view();
    if (!v.width || input::current.load(std::memory_order_relaxed)!=input::Mode::race) return false;
    const HudScale scale(v,prompts::paused.load(std::memory_order_relaxed));
    const int cx=left+320*16;
    for (unsigned i=0;i<count;++i) {
        auto& p=vertices[i].XYZ;
        p.X=int(cx+(int(p.X)-cx)*scale.x+.5f);
        p.Y=int(top+(int(p.Y)-top)*scale.y+.5f);
    }
    // Both passes cover the same glass. The composite's extra row
    // and columns are padding, outside the actual viewport.
    clip.x=int(320-128*scale.x+.5f);
    clip.z=int(320+127*scale.x+.5f);
    clip.y=int(33*scale.y+.5f);
    clip.w=int(90*scale.y+.5f);
    return true;
}

// The loading poster and race banners use tiles with a one-texel inset
// on all four sides. They arrive as separate draws on the Q=2 plane.
template<class Vertex>
inline bool paddedTile(const Vertex* vertices,unsigned count) {
    if (count!=6) return false;
    const float s=vertices->ST.S,t=2.f-vertices->ST.T;
    unsigned corners=0;
    for (unsigned i=0;i<count;++i) {
        const auto& p=vertices[i];
        if ((p.ST.S!=s && p.ST.S!=2.f-s) || (p.ST.T!=t && p.ST.T!=2.f-t)) return false;
        corners|=1u<<((p.ST.S==s)+2*(p.ST.T==t));
    }
    return corners==15;
}

// The active level can change from park to race while the same loading
// screen is still being drawn. Keep all nine tiles on the menu canvas.
template<class Vertex>
inline bool loadingCanvas(const Vertex* vertices,unsigned count,int left,int top) {
    const int x=int(vertices->XYZ.X)-left, y=int(vertices->XYZ.Y)-top;
    const float s=vertices->ST.S,t=2.f-vertices->ST.T;
    // The final tile is followed by two batches of rotating gears and
    // the label. The label can be flushed one field after the gears.
    static thread_local unsigned footer=0;
    if (footer && x>=0 && x<180*16 && y>=250*16 && y<420*16 && count%6==0) {
        --footer;
        return true;
    }
    footer=0;
    const bool column=(x==150*16 && s==2.f/256) || (x==404*16 && s==2.f/64) || (x==466*16 && s==2.f/32);
    const bool row=(std::abs(y-5*16)<=16 && t==2.f/256) ||
                   (std::abs(y-237*16)<=16 && t==2.f/128) || (y==352*16 && t==2.f/32);
    if (!column || !row || !paddedTile(vertices,count)) return false;
    if (s==2.f/32 && t==2.f/32) footer=3;
    return true;
}

template<class Vertex>
inline bool raceBannerTile(const Vertex* vertices,unsigned count,int left) {
    const float s=vertices->ST.S,t=2.f-vertices->ST.T;
    // The left column of the time trial HUD also uses padded icons.
    const int x=int(vertices->XYZ.X)-left;
    return x>=112*16 && x<=448*16 && (s==2.f/32 || s==2.f/64 || s==2.f/128 || s==2.f/256) &&
           (t==2.f/32 || t==2.f/64) && paddedTile(vertices,count);
}

// SLUS-21191 draws the race UI and hub radar on distinct constant Z/Q
// planes. Transform before vertex tracing so bounds and dirty rects agree.
template<class Vertex>
inline void layout(Vertex* vertices, unsigned count, int left, int top, int height=448, bool prompt=false) {
    if (!count) return;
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
    // The title, dialogs and pause menu share a fixed canvas with mouse
    // hit testing. Only the gameplay HUD follows the player's size slider.
    const auto v=view();
    const auto mode=input::current.load(std::memory_order_relaxed);
    const bool radar=mode==input::Mode::foot && z==0xf4240f;
    const bool loading=q==2.f && loadingCanvas(vertices,count,left,top);
    const bool menu=v.width && !radar && (loading || mode==input::Mode::menus || mode==input::Mode::splitRace ||
        (mode==input::Mode::race && prompts::results.load(std::memory_order_relaxed)) ||
        prompts::paused.load(std::memory_order_relaxed));
    const HudScale size(v,menu);
    const float scale=size.y;
    const int cx=left+320*16, cy=top+height*8;
    const float sx=size.x;
    // Keep multi-part models, gauges and race map markers together. In
    // the park, coin totals and centered tips can share a font draw.
    struct Anchor {int x=0,y=0;};
    const auto anchor=[&](unsigned first,unsigned n) -> Anchor {
        if (menu && mode!=input::Mode::race) return {};
        int x0=65535,y0=65535,x1=0,y1=0;
        for (unsigned i=first;i<first+n;++i) {
            const auto& p=vertices[i].XYZ;
            x0=std::min(x0,int(p.X)-left); x1=std::max(x1,int(p.X)-left);
            y0=std::min(y0,int(p.Y)-top); y1=std::max(y1,int(p.Y)-top);
        }
        if (radar) return {-1,1};
        // The mirror support extends through the top of the screen.
        if (mode==input::Mode::race && x0<=192*16 && x1>=447*16 && y0<0 && y1<=100*16)
            return {0,-1};
        if (menu) return {};
        // Only Start Now lives in the centered bottom row. Tutorial
        // buttons occupy the same columns, but the left-hand speech
        // bubble ends at y=372, including the Continue button's shadow.
        if (prompt && mode==input::Mode::race && y0>=375*16 && x0>=192*16 && x1<=320*16) return {};
        const int edge=x1<=300*16 ? -1 : x0>=340*16 ? 1 : 0;
        if (!edge) return {};
        if (mode==input::Mode::foot) {
            if (!icon && y1>90*16 && !(y0<0 && y1<150*16)) return {};
            return {edge,-1};
        }
        // The race map and its markers form one lower-left group.
        // Upper and lower gauges can share a single draw on the right.
        if (y1<=175*16) return {edge,-1};
        if (y0>=165*16) return {edge,1};
        if (edge==1 && y0<130*16 && y1>310*16) {
            for (unsigned i=first;i<first+n;++i)
                if (std::abs(int(vertices[i].XYZ.Y)-cy)<60*16) return {edge,0};
            return {edge,2}; // two disjoint gauges
        }
        return {edge,0};
    };
    const bool split=!menu && mode==input::Mode::foot && q==2.f && count%6==0;
    const bool banner=mode==input::Mode::race && q==2.f && raceBannerTile(vertices,count,left);
    const Anchor side=split || banner ? Anchor{} : anchor(0,count);
    const unsigned step=!icon && count%6==0 ? 6 : count;
    unsigned end=0;
    Anchor group=side;
    for (unsigned first=0;first<count;first+=step) {
        if ((step==6 || step==4 || step==3) && fitScreenCover(vertices+first,step,left,top,height))
            continue;
        if (split && first>=end) {
            // Group adjacent glyphs before deciding which side a label
            // belongs to. Never separate the letters of a centered line.
            end=first+step;
            while (end<count) {
                const auto& a=vertices[end-step].XYZ;
                const auto& b=vertices[end].XYZ;
                if (std::abs(int(a.X)-b.X)>48*16 || std::abs(int(a.Y)-b.Y)>12*16) break;
                end+=step;
            }
            group=anchor(first,end-first);
        }
        const float shift=group.x*320*16*(1.f-sx);
        for (unsigned i=first;i<first+step;++i) {
            auto& p=vertices[i].XYZ;
            const int vertical=group.y==2 ? (p.Y<cy ? -1 : 1) : group.y;
            // Round around the anchor. Rounding absolute coordinates
            // biases both ends of a centered quad right at half-steps.
            p.X=cx+int(std::round(shift+(int(p.X)-cx)*sx));
            p.Y=static_cast<unsigned>(cy+vertical*height*8*(1.f-scale)+(int(p.Y)-cy)*scale+.5f);
        }
    }
    if (v.trace) std::fprintf(stderr,"[hud] z=%x vertices=%u x=%g y=%g\n",z,count,sx,scale);
}
}
