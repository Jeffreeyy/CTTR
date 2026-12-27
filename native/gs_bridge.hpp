#pragma once
#include "pipeline.hpp"
#include "view.hpp"
#include "materials.hpp"
#include "gpu_draw.hpp"

namespace cttr::render {
// Only ordinary GS hardware submissions pass here. PCSX2 owns barriers,
// texture aliasing, DATE, feedback loops and the lifetime of every resource.
inline void submit(GSDevice& device, GSHWDrawConfig& cmd, bool triangleClass, float scale) {
    static thread_local GSVector4i bounds=GSVector4i::zero();
    const auto pending=bounds;
    bounds=GSVector4i::zero();
    if (triangleClass && cmd.rt && cmd.ds && cmd.tex &&
        cmd.topology == GSHWDrawConfig::Topology::Triangle && cmd.nindices >= 3) {
        if (cmd.depth.ztst >= 2 && cmd.depth.zwe && !cmd.vs.fst)
            worldSubmitted = true;
        if (pipeline.options.trace || effects().dynamic) pipeline.observe({{cmd.rt->GetWidth(), cmd.rt->GetHeight()},
                          {cmd.ds->GetWidth(), cmd.ds->GetHeight()},
                          {cmd.scissor.width(), cmd.scissor.height()},
                          {cmd.drawarea.width(), cmd.drawarea.height()},
                          static_cast<unsigned>(cmd.nindices / 3), scale, cmd.ps.sw_aniso > 1});
        if ((effects().dynamic || worldMode()) && cmd.blend.enable && cmd.blend.dst_factor==GSDevice::CONST_ONE &&
            cmd.blend.op==GSDevice::OP_ADD && cmd.depth.ztst>=2 && !cmd.depth.zwe && !cmd.vs.fst &&
            cmd.verts && cmd.nverts>=3) gatherLight(cmd);
        if ((worldMode() || effects().lighting || pipeline.active.count) && cmd.depth.ztst>=2 && cmd.depth.zwe && !cmd.vs.fst &&
            cmd.ps.tfx==0 && !cmd.blend.enable && cmd.verts && cmd.nverts) {
            if (pipeline.options.trace) {
                static bool logged=false;
                if (!logged) std::fprintf(stderr,"[lighting] vertex fill active\n");
                logged=true;
            }
            drawLit(device,cmd);
            return;
        }
    }
    if (gpu::enabled()) {
        if (gpu::pending && !triangleClass && cmd.tex && !cmd.ds && cmd.nverts==2 &&
            cmd.depth.ztst==1 && cmd.ps.tfx==1 && cmd.blend.enable) {
            // Only bypass the game's dark overlay after the replacement
            // pass succeeded on this receiver. Keep the fallback intact.
            if (gpu::apply(device,cmd.rt)) return;
        }
        else gpu::pending.reset();
        if (triangleClass && shadowVolume(cmd)) gpu::draw(device,cmd.rt,cmd.ds);
    }
    if ((effects().shadows || effects().advanced) && (device.GetRenderAPI()==RenderAPI::D3D12 || device.GetRenderAPI()==RenderAPI::Vulkan)) {
        if (!pending.rempty() && !triangleClass && cmd.tex && !cmd.ds && cmd.nverts==2 &&
            cmd.depth.ztst==1 && cmd.ps.tfx==1 && cmd.blend.enable &&
            cmd.rt && cmd.rt->GetWidth()==cmd.tex->GetWidth() && cmd.rt->GetHeight()==cmd.tex->GetHeight() &&
            compositeShadow(device,cmd,pending,scale)) return;
        if (triangleClass && shadowVolume(cmd)) bounds=cmd.drawarea;
    }
    device.RenderHW(cmd);
}
}
