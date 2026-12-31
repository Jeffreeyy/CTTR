#pragma once
#include "player/host/race.hpp"
#include "hud.hpp"
#include <cmath>

namespace cttr::online {
// A GS draw may be specific to a camera, common to both, or hidden on
// this client. Changes are local to the graphics processor.
enum class RaceDraw { common, local, hidden };

// Speed blur pastes a previous 320x224 image (two 320x112 views in
// split screen) over the high-resolution scene. Omit only this feedback
// chain. The glow and shadow passes use different buffers and primitives.
template<class Context,class Primitive>
bool speedBlur(const Context& ctx,const Primitive& prim) {
    if (!prim.TME || prim.FST) return false;
    const auto& clip=ctx.scissor.in;
    if (clip.x) return false;
    if (prim.PRIM==4 && ctx.FRAME.FBW==5 && ctx.FRAME.FBP==0x15e &&
        ctx.TEX0.TBP0==0x8c0 && !ctx.XYOFFSET.OFX && !ctx.XYOFFSET.OFY)
        return clip.z==321 && ((clip.y==0 && clip.w==225) ||
               ((clip.y==0 || clip.y==112) && clip.w==clip.y+113));
    return prim.PRIM==5 && prim.ABE && ctx.FRAME.FBW==10 && ctx.FRAME.FBP==0x46 &&
           ctx.TEX0.TBP0==0x2bc0 && clip.z==641 && ((clip.y==0 && clip.w==449) ||
           ((clip.y==0 || clip.y==224) && clip.w==clip.y+225));
}

// Online sessions use a fixed lens in the simulation. Match the sign,
// rotating drivers and vehicles to the native menu's local UI scale.
// HUD text and the flat background already pass through cttr::layout.
template<class Vertex,class Rect>
bool menuView(Vertex* vertices,unsigned count,int left,int top,const View& output,Rect& clip) {
    if (!count || vertices[0].RGBAQ.Q>=1.f || output.ratio()==raceAspect) return false;
    // The rotating models have their own smaller viewports inside the sign.
    const bool preview=(clip.y==121 && clip.w==317 && clip.z-clip.x==280) ||  // cars
                       (clip.y==168 && clip.w==336 && clip.z-clip.x==240);    // drivers
    if (!preview && !(clip.z-clip.x==640 && clip.y==0 && clip.w==448)) return false;
    const float sy=std::min(1.f,output.expansion());
    const float sx=sy*raceAspect/output.ratio();
    const int cx=left+320*16,cy=top+224*16;
    for (unsigned i=0;i<count;++i) {
        auto& p=vertices[i].XYZ;
        p.X=std::clamp(cx+int(std::round((int(p.X)-cx)*sx)),0,65535);
        if (sy!=1.f) p.Y=std::clamp(cy+int(std::round((int(p.Y)-cy)*sy)),0,65535);
    }
    if (preview) {
        clip.x=std::max(0,320+int(std::floor((clip.x-320)*sx)));
        clip.z=std::min(640,320+int(std::ceil((clip.z-320)*sx)));
        clip.y=224+int(std::floor((clip.y-224)*sy));
        clip.w=224+int(std::ceil((clip.w-224)*sy));
    }
    return preview;
}

// The race draws a pair of arrow sprites, then the native name glyphs
// above each opponent. Keep these in screen space and stack overlapping
// labels in crowded starts, without changing the markers or simulation.
struct NameTags {
    struct Box { int left,top,right,bottom; };
    Box labels[capacity]{};
    unsigned used=0, arrows=0;
    int pass=-1;
    float depth=0.f;
    template<class Vertex>
    void place(Vertex* v,unsigned n,int left,int top,int base,int seat,int tw,int th,int prim) {
        if (pass!=base) { used=arrows=0; pass=base; }
        if (!n || seat!=1+base/224) return;
        const float q=v[0].RGBAQ.Q;
        if (prim==4 && n==4 && tw==6 && th==7) {
            arrows=depth==q?arrows+1:1;
            depth=q;
            // Do not let a label or arrow fill the camera when another
            // car crosses directly between the local driver and camera.
            if (q>.09f && q<1.f) {
                int x=0,y=0;
                for (unsigned i=0;i<4;i++) { x+=v[i].XYZ.X; y+=v[i].XYZ.Y; }
                x/=4; y/=4;
                for (unsigned i=0;i<4;i++) {
                    auto& p=v[i].XYZ;
                    p.X=x+int((int(p.X)-x)*.09f/q);
                    p.Y=y+int((int(p.Y)-y)*.09f/q);
                }
            }
            return;
        }
        const bool marker=arrows>=2 && q>depth && q<2.f*depth;
        arrows=0;
        if (!marker || used==capacity || prim!=3 || n%6 || tw!=8 || th!=8) return;
        Box box{65536,65536,0,0};
        for (unsigned i=0;i<n;++i) {
            const auto& p=v[i].XYZ;
            box.left=std::min(box.left,int(p.X));
            box.right=std::max(box.right,int(p.X));
            box.top=std::min(box.top,int(p.Y));
            box.bottom=std::max(box.bottom,int(p.Y));
        }
        const int center=(box.right+box.left)/2;
        const int extent=std::min(40*16,(box.right-box.left)*2/5);
        const int h=std::min(14*16,(box.bottom-box.top)*4/5);
        if (!extent || !h) return;
        const int span=std::max(extent+32,int(160*16*view().ratio()/raceAspect));
        const int cx=std::clamp(center,left+320*16-span+extent+32,left+320*16+span-extent-32);
        const int limit=top+(base+4)*16;
        int y=std::clamp(box.bottom-h,limit,top+(base+220)*16-h);
        for (unsigned step=0;step<used;++step) {
            const int before=y;
            for (unsigned j=0;j<used;++j) {
                const auto& other=labels[j];
                if (cx+extent+32>other.left && cx-extent-32<other.right &&
                    y+h+24>other.top && y-24<other.bottom)
                    y=std::max(limit,other.top-h-24);
            }
            if (before==y) break;
        }
        labels[used++]={cx-extent,y,cx+extent,y+h};
        for (unsigned i=0;i<n;++i) {
            auto& p=v[i].XYZ;
            p.X=cx+(int(p.X)-center)*(2*extent)/(box.right-box.left);
            p.Y=y+(int(p.Y)-box.top)*h/(box.bottom-box.top);
        }
    }
};
inline thread_local NameTags nameTags;

template<class Vertex,class Rect>
RaceDraw worldView(Vertex* vertices,unsigned count,int left,int top,Rect& clip,int seat) {
    // The two world passes have the same 640-wide lens and half-height
    // scissor. The shadow resolve and screen effects add padding.
    if (!seat || clip.x || (clip.y!=0 && clip.y!=224)) return RaceDraw::common;
    const bool shadow=!left && !top && clip.z==641 && clip.w==clip.y+226;
    const bool effect=left && clip.z==641 && clip.w==clip.y+225;
    if (!shadow && !effect && !(clip.z==640 && clip.w==clip.y+224)) return RaceDraw::common;
    const int base=clip.y;
    if (seat!=1+base/224) return RaceDraw::hidden;
    // The game always simulates a 16:9 screen on both machines. Account
    // for the local window here, including when switching to fullscreen.
    const float sx=2.f*raceAspect/view().ratio();
    for (unsigned i=0;i<count;++i) {
        auto& v=vertices[i];
        if (shadow) {
            // The local shadow mask is now full height as well.
            v.XYZ.Y=std::clamp((int(v.XYZ.Y)-base*16)*2,0,65535);
            v.V=std::clamp((int(v.V)-base*16)*2,0,65535);
        } else {
            // Project at full resolution about the local optical center.
            const int x=int(v.XYZ.X)-left-320*16;
            const int y=int(v.XYZ.Y)-top-(base+112)*16;
            v.XYZ.X=std::clamp(left+320*16+int(std::round(sx*x)),0,65535);
            v.XYZ.Y=std::clamp(top+224*16+2*y,0,65535);
        }
    }
    clip.y=0;
    clip.z=640;
    clip.w=448;
    return RaceDraw::local;
}

// The arenas can batch both players' text with a shared clock in one
// draw. Move whole glyphs, including their shadows, by the baseline of
// each quad. Splitting at a vertex boundary can stretch a digit across
// the screen. Positions here are in the original 640 x 448 canvas.
template<class Vertex>
bool arenaText(Vertex* vertices,unsigned count,int left,int top,int seat,Mode mode) {
    if (mode!=Mode::battle && mode!=Mode::stunt) return false;
    const HudScale size(view());
    bool changed=false;
    for (unsigned i=0;i+6<=count;i+=6) {
        const auto& first=vertices[i].XYZ;
        const int x=(int(first.X)-left)/16, y=(int(first.Y)-top)/16;
        const bool lower=y>300;
        int dx=0,dy=0,anchor=0;
        bool shared=false;
        if (x>=78 && x<=125 && std::abs(y-(lower?371:67))<=3) {
            dy=lower?-320:-16; // ordinal suffix
        } else if (mode==Mode::battle && x>=30 && x<200) {
            // The lower player has the leader and points rows reversed.
            if (std::abs(y-(lower?351:119))<=3) dy=lower?-248:-16;
            else if (std::abs(y-(lower?332:139))<=3) dy=lower?-209:-16;
            else continue;
        } else if (mode==Mode::stunt && std::abs(y-(lower?393:90))<=4) {
            if (x<320) {
                dx=-70;
                dy=lower?-272:31; // score below place
            } else {
                anchor=640;       // current trick value
                dy=lower?-286:17;
            }
        } else if (mode==Mode::stunt && x>=210 && x<=430 && std::abs(y-252)<=4) {
            anchor=320;
            shared=true;
            dy=-178;
        } else continue;
        changed=true;
        for (unsigned j=i;j<i+6;++j) {
            auto& p=vertices[j].XYZ;
            if (!shared && lower!=(seat==2)) {
                p.X=left;
                p.Y=top;
                continue;
            }
            p.X=left+anchor*16+int(std::round((int(p.X)-left+(dx-anchor)*16)*size.x));
            p.Y=top+int(std::round((int(p.Y)-top+dy*16)*size.y));
        }
    }
    return changed;
}

// The race overlay is one 640x448 canvas. The game batches the two
// meters together and can append points to the lap text in the same draw.
// Keep groups anchored independently of the world projection.
template<class Vertex>
RaceDraw raceHud(Vertex* vertices,unsigned count,int left,int top,int seat,int tw,int th,int prim) {
    if (!seat || !count || (prim!=3 && prim!=4)) return RaceDraw::common;
    const auto z=vertices[0].XYZ.Z;
    const auto q=vertices[0].RGBAQ.Q;
    const bool item=q==1.f && z>=0xe00000 && z<0xf40000;
    if (!item && (z!=0x2edb03 || q!=2.f)) return RaceDraw::common;
    const bool list=prim==3 && count%6==0;
    if (list && !item && tw==8 && th==8 && game &&
        arenaText(vertices,count,left,top,seat,game->mode)) return RaceDraw::local;
    // The black rule is also the first quad of the combined preview
    // and pause backgrounds. Leave the other panels on the menu canvas.
    if (list && tw==3 && th==3) {
        const auto& a=vertices[0].XYZ;
        const auto& b=vertices[2].XYZ;
        if (std::abs(int(a.X)-int(b.X))>=639*16 &&
            std::abs(int(a.Y)-top-224*16)<4*16 && std::abs(int(b.Y)-top-224*16)<4*16) {
            if (count==6) return RaceDraw::hidden;
            for (int i=1;i<6;++i) vertices[i].XYZ=a;
            // The first curved panel can share the split-screen divider.
            if (raceMatte(vertices+6,count-6,left,top)) return RaceDraw::local;
        }
        return RaceDraw::common;
    }
    const int x=int(vertices[0].XYZ.X)-left;
    const int y=int(vertices[0].XYZ.Y)-top;
    enum class Part { rank, map, gauge, boost, finish };
    Part part;
    if (list && (tw==7 || tw==8) && (th==5 || th==6) && count==6 &&
        x>=220*16 && x<=365*16 && raceBannerTile(vertices,count,left)) {
        part=Part::finish;
    } else if (list && x>=30*16 && x<=130*16 && (tw==6 || (tw==8 &&
               (count>=60 || (count>=12 && x>=78*16 && (y<=83*16 || y>=354*16))))) &&
               ((y>=40*16 && y<=125*16) || (y>=325*16 && y<=407*16))) {
        part=Part::rank;
    } else if (list && ((tw==8 && th==8 && count==6 && std::abs(x-40*16)<16) ||
               ((tw==4 || tw==5) && x>=30*16 && x<185*16 && y>=130*16 && y<=325*16))) {
        part=Part::map;
    } else if (x>=500*16 && x<=610*16 && y>=20*16 &&
               (item || (list && (tw==5 || (tw==8 && th==8 && count<=48))) ||
                (prim==4 && tw==3 && th==3))) {
        part=Part::gauge;
    } else if (prim==4 && !item && (tw==3 || tw==5 || tw==6) && x>=160*16 && y>=115*16) {
        part=x>=490*16?Part::gauge:Part::boost;
    } else return RaceDraw::common;

    const HudScale size(view());
    const bool guest=seat==2;
    if (part==Part::rank && (y>224*16)!=guest) return RaceDraw::hidden;
    if (part==Part::finish && (y>200*16)!=guest) return RaceDraw::hidden;
    bool lapLine=false;
    for (unsigned i=0;i<count;++i) {
        auto& p=vertices[i].XYZ;
        float px=int(p.X)-left,py=int(p.Y)-top;
        int ox=320*16,oy=448*16;
        if (part==Part::rank && px<150*16) {
            ox=oy=0;
            // The number of suffix and shadow quads varies by rank.
            // Identify the upper lap line by its original position.
            if (!(i%6)) {
                lapLine=false;
                for (unsigned j=i;tw==8 && j<i+6;++j)
                    if (int(vertices[j].XYZ.Y)-top<349*16) lapLine=true;
            }
            if (guest) py-=(lapLine?244:320)*16;
            else py-=16*16;
        } else if (part==Part::map) {
            ox=0;
            py+=104*16;
        } else if (part==Part::finish) {
            // The knockout badge can still appear at the top center
            // after crossing the line. Leave it a separate row.
            oy=114*16;
            py+=(48.f-(guest?191.5f:0.f))*16;
        } else {
            // The weapon counter and both cars' gauges can all be in
            // one strip. The lower counter starts above the lower meter.
            const bool gauge=part==Part::gauge;
            if ((py>(gauge?224:280)*16)!=guest) {
                p.X=left;
                p.Y=top;
                continue;
            }
            if (gauge) ox=640*16;
            if (gauge && py<(guest?318:123)*16) {
                oy=0;
                if (guest) py-=191.5f*16;
            } else if (!guest) py+=196.5625f*16;
        }
        p.X=left+int(ox+(px-ox)*size.x+.5f);
        p.Y=top+int(oy+(py-oy)*size.y+.5f);
    }
    return RaceDraw::local;
}
}
