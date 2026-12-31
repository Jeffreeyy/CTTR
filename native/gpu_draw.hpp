#pragma once
#include "world.hpp"

namespace cttr::gpu {
// Use the utility pipeline's existing descriptor layout. All depth transfers
// are GPU-to-GPU and the original depth/stencil attachment stays intact.
inline GSDevice::RecycledTexture pending,scratch;
inline void reset() {
    pending.reset();
    scratch.reset();
    sceneStarted=false;
    if (enabled()) {
        world::scene().casters.wait();
        world::scene().upload={};
        world::scene().mesh.stamp=0;
    }
}
inline void draw(GSDevice& device, GSTexture* target, GSTexture* depth) {
    auto& scene=world::scene();
    scene.casters.wait();
    auto& mesh=scene.mesh;
    const auto& pose=scene.pose;
    if (!pose.fx || mesh.shaded || !target || !depth || !depth->IsDepthStencil() ||
        target->GetFormat()!=GSTexture::Format::Color) return;
    const bool characters=scene.foot && !scene.characters.empty() && target->GetWidth()>=1152;
    if (!worldMode() && !characters) return;
    int w=target->GetWidth(),h=target->GetHeight();
    if (w!=depth->GetWidth() || h!=depth->GetHeight() || w<896 ||
        2*w>int(device.GetMaxTextureSize())) return;
    using Texture=GSDevice::RecycledTexture;
    // The GS expands its 640x448 scene to 640x480 in play. Reserve
    // both heights once. The depth pack and shader still use active rows.
    const int rows=std::max(h,3*w/4);
    bool reuse=scratch && scratch->GetWidth()==2*w && scratch->GetHeight()>=h+512;
    Texture atlas=reuse ? std::move(scratch) :
        Texture(device.CreateRenderTarget(2*w,rows+512,GSTexture::Format::Color,false));
    if (!atlas && rows!=h)
        atlas.reset(device.CreateRenderTarget(2*w,h+512,GSTexture::Format::Color,false));
    if (!atlas) return;
    // Keep a single 480-line D3D depth surface in the normal GS pool
    // while drawing the 448-line scene. It is reclaimable on memory
    // pressure and becomes the scene depth buffer at the mode switch.
    if (device.GetRenderAPI()==RenderAPI::D3D12 && w==3840 && h==2688 &&
        (!reuse || mesh.stamp%12==0)) {
        Texture depthReserve(device.CreateDepthStencil(w,rows,false));
    }

    auto pack=[&](GSTexture* src,int x,int y) {
        device.StretchRect(src,atlas.get(),GSVector4(float(x),float(y),float(x+src->GetWidth()),float(y+src->GetHeight())),
                           ShaderConvert::DEPTH32_TO_RGBA8,Filter::Nearest);
    };
    pack(depth,w,0);
    unsigned triangles=0;
    auto raster=[&](int size,int x,const auto& vertices,ShadowBatch& batch) {
        Texture shadow(device.CreateDepthStencil(size,size,true));
        if (!shadow) return false;
        device.ClearDepth(shadow.get(),0.f);
        if (projectOnDevice) {
            const unsigned total=unsigned(batch.faces.size())+(batch.scenery && !batch.scenery->active.empty() ? batch.scenery->submitted : 0);
            if (total) {
                triangles+=total;
                pass.shadow=&batch;
                device.FilterShadowMask(target,shadow.get());
                pass.shadow=nullptr;
            }
        } else if (!vertices.empty()) {
            pass.vertices=vertices.data();
            pass.count=unsigned(vertices.size());
            triangles+=pass.count/3;
            device.FilterShadowMask(target,shadow.get());
            pass.vertices=nullptr;
        }
        pack(shadow.get(),x,h);
        return true;
    };
    auto param=[](int i,Vec v,float w) {
        float* p=pass.params+4*i;
        p[0]=v.x;p[1]=v.y;p[2]=v.z;p[3]=w;
    };
    param(0,pose.right*(1.f/pose.fx),float(w));
    param(1,pose.up*(1.f/pose.fy),float(h));
    const bool maps=worldMode() && scene.maps;
    param(2,pose.forward,float(maps)+2.f*float(characters));
    ShadowBatch worldBatch{mesh.faces,&mesh}, actors{scene.characters};
    scene.upload.bind(worldBatch,actors);
    for (int i=0;i<2;++i) {
        const float span=scene.cascadeSpan(i);
        Vec origin=scene.origin(i);
        param(3+i,{(origin.x-pose.eye.dot(world::across))*512/span,
                   (origin.y-pose.eye.dot(world::along))*512/span,origin.z-pose.eye.dot(world::sun)},
                   float(!i && worldMode() && scene.lights));
        if (!i && characters) {
            // Reserve a separate map for animated silhouettes. The original
            // winding buffer can bleed up walls or fill an entire rectangle.
            if (projectOnDevice) actors.directional(origin,span);
            else mesh.projectSun(origin,span,scene.characters);
            if (!raster(512,1792,mesh.upload,actors)) return;
        }
        if (!maps) continue;
        if (projectOnDevice) worldBatch.directional(origin,span);
        else if (!scene.projected) mesh.projectSun(origin,span);
        if (!raster(512,512*i,scene.projected ? scene.directional[i] : mesh.upload,worldBatch)) return;
    }
    param(5,{},0);param(6,{},0);param(7,{},0);
    for(unsigned i=0;i<std::min(2u,scene.count);i++) {
        const auto& l=scene.lamps[i];
        param(i?7:5,l.pos-pose.eye,l.radius);
        if (!i) param(6,l.color,0);
        else {
            auto byte=[](float c){return std::clamp(int(128*c+.5f),0,255);};
            pass.params[19]=float(byte(l.color.x)+256*byte(l.color.y)+65536*byte(l.color.z));
        }
    }
    if (scene.count && scene.maps) {
        mesh.prepareCube(scene.lamps[0].pos,scene.lamps[0].radius);
        ShadowBatch local{mesh.localFaces};
        for(int face=0;face<6;face++) {
            if (projectOnDevice) local.lamp(scene.lamps[0].pos,face);
            else {
                mesh.upload.clear();
                mesh.appendProjected(mesh.localFaces,[&](Vec v) {
                    Vec q=world::Cube::orient(v-scene.lamps[0].pos,face/2);
                    return Vertex{q.x,-q.y,.18f,(face&1)?-q.z:q.z};
                });
            }
            if (!raster(128,1024+face*128,mesh.upload,local)) return;
        }
    }
    // The GS can grow its allocation to 480 rows while the rendered
    // viewport stays at 640x448. Use the same projection as Pose::position.
    // Preserve the actual height in upRay.w for atlas addresses.
    const int viewport=std::min(h,(w*448+320)/640);
    pass.params[27]=float(viewport);
    if(view().trace)
        std::fprintf(stderr,"[viewport] buffer=%dx%d projection=%dx%d\n",w,h,w,viewport);
    pending=std::move(atlas);
    // The fly-in camera can see the track before it sees the grid.
    // Report the first live split-screen vehicle rig as well.
    static bool logged=false,loggedGrid=false;
    const bool grid=pose.panel && pose.count;
    if (view().trace || !logged || (grid && !loggedGrid))
        std::fprintf(stderr,"[gpu-world] target=%dx%d triangles=%u history=%u lights=%u maps=%d level=%s static=%u outside=%u actors=%u proxy=%u rigs=%u wheels=%u projection=%s\n",
                     w,h,triangles,mesh.retained,scene.count,int(scene.maps),pose.level,mesh.submitted,mesh.outsideCount(pose),pose.count,mesh.actorFaces,
                     unsigned(std::count_if(pose.actors,pose.actors+pose.count,[](auto& a){return a.animated;})),
                     pose.count?pose.actors[0].wheelCount:0u,projectOnDevice ? "gpu" : "cpu");
    logged=true;
    loggedGrid|=grid;
}
inline bool apply(GSDevice& device, GSTexture* target) {
    auto atlas=std::move(pending);
    if (!atlas || !target || target->GetWidth()*2!=atlas->GetWidth() ||
        target->GetHeight()!=int(pass.params[7]) || target->GetHeight()+512>atlas->GetHeight() || target->GetFormat()!=GSTexture::Format::Color) return false;
    device.CopyRect(target,atlas.get(),target->GetRect(),0,0);
    sceneStarted=true;
    pass.lighting=true;
    device.FilterShadowMask(atlas.get(),target);
    pass.lighting=false;
    // Recycle storage only. Both colour and depth are overwritten before sampling.
    scratch=std::move(atlas);
    world::scene().mesh.shaded=true;
    if (view().trace) std::fprintf(stderr,"[gpu-shade] applied actors=%d\n",int(pass.params[11]>=2));
    return pass.params[11]>=2;
}
}
