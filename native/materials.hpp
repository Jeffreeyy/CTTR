#pragma once
#include "effects.hpp"
#include <algorithm>
#include <array>
#include <vector>

namespace cttr::render {
// Both on-foot and race volumes use flat, untextured triangles with
// a strict depth test and paired winding colors.
inline bool shadowVolume(const GSHWDrawConfig& cmd) {
    if (!cmd.rt || !cmd.ds || cmd.tex || cmd.depth.zwe || cmd.depth.ztst != 3 ||
        cmd.ps.tfx != 4 || cmd.vs.iip || cmd.nverts < 6 || !cmd.verts ||
        cmd.rt->GetFormat() != GSTexture::Format::Color ||
        cmd.topology != GSHWDrawConfig::Topology::Triangle) return false;
    return world::volumeColors(cmd.verts,cmd.nverts);
}

// CTTR thresholds its volume mask during composition. Capture the small
// affected rectangle on either side of that operation to recover coverage.
// Never blur the scene color, depth buffer, or HUD.
inline bool compositeShadow(GSDevice& device, GSHWDrawConfig& cmd, GSVector4i area, float scale) {
    auto* target=cmd.rt;
    if (!target || target->GetFormat()!=GSTexture::Format::Color || area.rempty()) return false;
    auto tile=[](int& lo, int& hi, int limit) {
        lo=std::max(0,(lo-12)&~127);
        hi=std::min(limit,(hi+139)&~127);
    };
    tile(area.x,area.z,target->GetWidth());
    tile(area.y,area.w,target->GetHeight());
    const int w=area.width(), h=area.height();
    if (w<=0 || h<=0 || w*2>int(device.GetMaxTextureSize())) return false;
    GSDevice::RecycledTexture src(device.CreateRenderTarget(w*2,h,GSTexture::Format::Color,false));
    GSDevice::RecycledTexture dst(device.CreateRenderTarget(w,h,GSTexture::Format::Color,false));
    if (!src || !dst) return false;
    device.CopyRect(target,src.get(),area,0,0);
    device.RenderHW(cmd);
    device.CopyRect(target,src.get(),area,w,0);
    shadowRadius=std::clamp(scale*.34f,.65f,3.f);
    device.FilterShadowMask(src.get(),dst.get());
    shadowRadius=0;
    device.CopyRect(dst.get(),target,dst->GetRect(),area.x,area.y);
    if (pipeline.options.trace) std::fprintf(stderr,"[shadow] %dx%d scale=%g\n",w,h,scale);
    return true;
}

// Only use colored additive effects. Store coordinates in fractions of the
// target width, including Y, to keep radial attenuation isotropic.
inline void gatherLight(const GSHWDrawConfig& cmd) {
    const auto& box=cmd.drawarea;
    float inv=1.f/cmd.rt->GetWidth();
    float span=std::max(box.width(),box.height())*inv;
    if (span < .006f || span > .46f || box.rempty()) return;
    const auto c=cmd.verts[0].RGBAQ;
    if (!(c.Q>0 && c.Q<1) || std::max({c.R,c.G,c.B})<42 || c.A<16) return;
    float power=std::min(1.f,c.A/128.f)/128.f;
    if (worldMode()) {
        auto& world=cttr::world::scene();
        auto& pose=world.pose;
        if (pose.fx) {
            Vec center{};
            for(unsigned i=0;i<cmd.nverts;i++) {
                const auto& v=cmd.verts[i];
                if (!(v.RGBAQ.Q>.009f && v.RGBAQ.Q<1.f)) return;
                center=center+pose.position(int(v.XYZ.X)-32768,int(v.XYZ.Y)-32768,v.RGBAQ.Q);
            }
            world.emit(center*(1.f/cmd.nverts),{c.R*power,c.G*power,c.B*power},span*1.6f/(pose.fx*c.Q));
        }
        return;
    }
    pipeline.incoming.add({(box.x+box.z)*.5f*inv,(box.y+box.w)*.5f*inv,c.Q,
        std::clamp(span*1.35f,.04f,.32f),c.R*power,c.G*power,c.B*power});
}

inline void illuminate(const GSHWDrawConfig& cmd, GSVertex& v) {
    auto& c=v.RGBAQ;
    if (!(c.Q>0)) return;
    const auto& vs=cmd.cb_vs;
    float x=(v.XYZ.X*vs.vertex_scale.x-vs.vertex_offset.x+1)*.5f;
    float y=(v.XYZ.Y*vs.vertex_scale.y-vs.vertex_offset.y+1)*.5f*cmd.rt->GetHeight()/cmd.rt->GetWidth();
    float r=0,g=0,b=0;
    for (unsigned i=0;i<pipeline.active.count;i++) {
        const auto& l=pipeline.active.lights[i];
        float dx=x-l.x, dy=y-l.y;
        // Reject unrelated surfaces at different reciprocal projection depth.
        float dz=.48f*(c.Q-l.q)/(c.Q+l.q);
        float a=1-(dx*dx+dy*dy+dz*dz)/(l.radius*l.radius);
        if (a<=0) continue;
        a*=a;
        r+=a*l.r; g+=a*l.g; b+=a*l.b;
    }
    auto light=[](unsigned value,float energy) {
        if (!value || value>=160) return value;
        return value+unsigned(std::min(energy,1.f)*(160-value)*.16f+.5f);
    };
    c.R=light(c.R,r); c.G=light(c.G,g); c.B=light(c.B,b);
}

inline void shadeWorld(const GSHWDrawConfig& cmd, std::vector<GSVertex>& vertices) {
    auto& scene=world::scene();
    if (!scene.pose.fx || !cmd.indices || cmd.indices_per_prim!=3) return;
    struct Sample { Vec point, normal; bool valid; };
    static thread_local std::vector<Sample> samples;
    samples.assign(vertices.size(),{});
    for (unsigned i=0;i<vertices.size();i++) {
        const auto& v=vertices[i];
        float q=v.RGBAQ.Q;
        if (!(q>.009f && q<1.f)) continue;
        samples[i]={scene.pose.position(int(v.XYZ.X)-32768,int(v.XYZ.Y)-32768,q),{},true};
    }
    for (unsigned i=2;i<cmd.nindices;i+=3) {
        unsigned ia=cmd.indices[i-2],ib=cmd.indices[i-1],ic=cmd.indices[i];
        if (std::max({ia,ib,ic})>=samples.size()) continue;
        auto& a=samples[ia]; auto& b=samples[ib]; auto& c=samples[ic];
        if (!a.valid || !b.valid || !c.valid) continue;
        Vec n=(b.point-a.point).cross(c.point-a.point);
        if (n.dot(scene.pose.eye-a.point)<0) n=n*(-1);
        a.normal=a.normal+n; b.normal=b.normal+n; c.normal=c.normal+n;
    }
    for (unsigned i=0;i<vertices.size();i++) {
        const auto& s=samples[i];
        if (!s.valid || s.normal.dot(s.normal)<1e-14f) continue;
        Vec gain=scene.shade(s.point,s.normal);
        auto apply=[](unsigned value,float energy) {
            return unsigned(std::clamp(value*(1+std::clamp(energy,-.12f,.25f))+.5f,0.f,255.f));
        };
        auto& c=vertices[i].RGBAQ;
        c.R=apply(c.R,gain.x); c.G=apply(c.G,gain.y); c.B=apply(c.B,gain.z);
    }
}

// Lift midtone irradiance on modulated, opaque world geometry. Keep black,
// neutral modulation (128), overbright colors, and alpha completely intact.
inline void drawLit(GSDevice& device, GSHWDrawConfig& cmd) {
    // Keep the GS vertex stream intact. The D3D12 vertex shader can do
    // the integer lift when no CPU light pass needs the resulting bytes.
    if (!pipeline.active.count && (!worldMode() || gpu::enabled()) &&
        device.GetRenderAPI()==RenderAPI::D3D12) {
        cmd.vs.cttr_lift=effects().lighting;
        device.RenderHW(cmd);
        cmd.vs.cttr_lift=0;
        return;
    }
    static thread_local std::vector<GSVertex> vertices;
    const auto* original=cmd.verts;
    vertices.assign(original,original+cmd.nverts);
    if (effects().lighting) {
        static constexpr auto lift=[] {
            std::array<unsigned char,256> table{};
            for (unsigned c=0;c<256;c++) table[c]=c>=128 ? c : c + (c*(128-c)+384)/768;
            return table;
        }();
        for (auto& vertex : vertices) {
            auto& c=vertex.RGBAQ;
            c.R=lift[c.R]; c.G=lift[c.G]; c.B=lift[c.B];
        }
    }
    if (pipeline.active.count)
        for (auto& vertex:vertices) illuminate(cmd,vertex);
    if (worldMode() && !gpu::enabled()) shadeWorld(cmd,vertices);
    cmd.verts=vertices.data();
    device.RenderHW(cmd);
    cmd.verts=original;
}
}
