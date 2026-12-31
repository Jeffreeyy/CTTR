#pragma once
#include "gpu_geometry.hpp"
#include "render_worker.hpp"
#include <algorithm>
#include <vector>

namespace cttr::world {
struct DepthMap {
    int size;
    float scale;
    Vec center;
    std::vector<float> depth;
    int faces=0;
    DepthMap(int n,float span):size(n),scale(n/span),depth(n*n){}
    void clear(Vec target) {
        center={std::round(target.dot(across)*scale),std::round(target.dot(along)*scale),target.dot(sun)};
        std::fill(depth.begin(),depth.end(),-1e9f);
        faces=0;
    }
    Vec project(Vec p)const {
        return {p.dot(across)*scale-center.x+size*.5f,p.dot(along)*scale-center.y+size*.5f,p.dot(sun)-center.z};
    }
    void triangle(Vec a,Vec b,Vec c) {
        raster(project(a),project(b),project(c));
    }
    void raster(Vec a,Vec b,Vec c) {
        float left=std::min({a.x,b.x,c.x}), top=std::min({a.y,b.y,c.y});
        float right=std::max({a.x,b.x,c.x}), bottom=std::max({a.y,b.y,c.y});
        if (right<0 || bottom<0 || left>=size || top>=size) return;
        Vec u=b-a,v=c-a;
        float det=u.x*v.y-u.y*v.x;
        if (std::abs(det)<.01f) return;
        int x0=std::max(0,int(std::ceil(left))), x1=std::min(size-1,int(right));
        int y0=std::max(0,int(std::ceil(top))), y1=std::min(size-1,int(bottom));
        float sx=v.y/det,sy=-v.x/det,tx=-u.y/det,ty=u.x/det;
        ++faces;
        for(int y=y0;y<=y1;y++) {
            float s=(x0-a.x)*sx+(y-a.y)*sy,t=(x0-a.x)*tx+(y-a.y)*ty;
            float* row=depth.data()+y*size;
            for(int x=x0;x<=x1;x++,s+=sx,t+=tx)
                if (s>=0 && t>=0 && s+t<=1) row[x]=std::max(row[x],a.z+s*u.z+t*v.z);
        }
    }
    float coverage(Vec p,float bias,float& weight)const {
        Vec q=project(p);
        float edge=std::min({q.x,q.y,size-1-q.x,size-1-q.y});
        weight=std::clamp((edge-1)*.05f,0.f,1.f);
        if (!weight) return 0;
        return compare(q,bias/scale);
    }
    float compare(Vec q,float offset)const {
        int x=int(q.x),y=int(q.y);
        float f=q.x-x,g=q.y-y;
        auto test=[&](int i){return depth[i]>q.z+offset ? 1.f:0.f;};
        int i=y*size+x;
        return (1-g)*((1-f)*test(i)+f*test(i+1))+g*((1-f)*test(i+size)+f*test(i+size+1));
    }
};
struct Lamp { Vec pos,color; float radius; };
// Six 90 degree views of the strongest local emitter. Project after
// near-plane clipping, interpolating reciprocal distance along each face.
struct Cube {
    static constexpr int side=96;
    DepthMap faces[6]={{side,1},{side,1},{side,1},{side,1},{side,1},{side,1}};
    Lamp lamp{};
    void begin(Lamp l) {
        lamp=l;
        for(auto& f:faces) f.clear({});
    }
    static Vec orient(Vec p,int axis) {
        return axis==0 ? Vec{p.y,p.z,p.x}:axis==1 ? Vec{p.z,p.x,p.y}:p;
    }
    static Vec project(Vec p) {
        float inv=1.f/p.z;
        return {(1+p.x*inv)*(.5f*(side-2)),(1+p.y*inv)*(.5f*(side-2)),inv};
    }
    void triangle(Vec a,Vec b,Vec c) {
        a=a-lamp.pos; b=b-lamp.pos; c=c-lamp.pos;
        for(int k=0;k<3;++k) {
            Vec u=orient(a,k),v=orient(b,k),w=orient(c,k);
            if (std::min({u.z,v.z,w.z})>lamp.radius || std::max({u.z,v.z,w.z})< -lamp.radius) return;
        }
        for(int k=0;k<6;k++) {
            Vec t[]={orient(a,k/2),orient(b,k/2),orient(c,k/2)};
            if (k&1) for(auto& p:t) p.z=-p.z;
            constexpr float nearZ=.18f;
            float limit=std::max({t[0].z,t[1].z,t[2].z});
            if (limit<nearZ || std::min({t[0].x,t[1].x,t[2].x})>limit ||
                std::max({t[0].x,t[1].x,t[2].x})< -limit ||
                std::min({t[0].y,t[1].y,t[2].y})>limit ||
                std::max({t[0].y,t[1].y,t[2].y})< -limit) continue;
            Vec points[4];
            unsigned n=0;
            Vec last=t[2];
            for(auto p:t) {
                if ((p.z>=nearZ)!=(last.z>=nearZ))
                    points[n++]=project(last+(p-last)*((nearZ-last.z)/(p.z-last.z)));
                if (p.z>=nearZ) points[n++]=project(p);
                last=p;
            }
            for(unsigned i=2;i<n;i++) faces[k].raster(points[0],points[i-1],points[i]);
        }
    }
    float coverage(Vec p)const {
        Vec d=p-lamp.pos;
        float x=std::abs(d.x),y=std::abs(d.y),z=std::abs(d.z);
        int axis=x>=y && x>=z ? 0:y>=z ? 1:2;
        Vec f=orient(d,axis);
        int face=2*axis+(f.z<0);
        f.z=std::abs(f.z);
        if (f.z<.25f) return 0;
        Vec q=project(f);
        q.x=std::clamp(q.x,0.f,float(side-2));
        q.y=std::clamp(q.y,0.f,float(side-2));
        return faces[face].compare(q,.04f*q.z+.04f*q.z*q.z);
    }
};
// Split-screen lists alternate cameras several times for the sky, track,
// vehicles and effects. Each switch has a packed A+D write to SCISSOR_1.
// Track only complete register packets, never texture or vertex payloads.
struct RacePass {
    unsigned panel=0;
    template<class Quad>
    void registers(const Quad* packet,unsigned count) {
        if (count<2 || packet->half[1]!=0xe || packet->half[0]>>60!=1 ||
            (packet->half[0]&0x7fff)!=count-1 || ((packet->half[0]>>58)&3)) return;
        for (unsigned i=1;i<count;++i) {
            if (packet[i].half[1]!=0x40) continue;
            const auto clip=packet[i].half[0];
            panel=clip==(639ull<<16 | 223ull<<48) ? 1 :
                  clip==(639ull<<16 | 224ull<<32 | 447ull<<48) ? 2 : 0;
        }
    }
};

// The game submits a winding mask between opaque scenery and the
// character pass. Use the same boundary for animation and shadow casters.
template<class Frame,class Command>
inline bool volumePacket(const Frame& frame,const Command& c) {
    if (c.path!=1 || c.count<7) return false;
    const auto* p=frame.data.data()+c.start;
    const unsigned n=p->half[0]&32767;
    const unsigned color=p[1].half[0]&255;
    return (p->half[0]>>60)==2 && (p->half[1]&255)==0x41 &&
           n%3==0 && c.count==1+2*n && (color==8 || color==255);
}

// Clipping the on-foot shadow into triangle fans can set alpha to 1
// and leave varying Q values. This pass is untextured, so only the two
// winding colors and their near-zero alpha identify the mask.
template<class Vertex>
inline bool volumeColors(const Vertex* vertices,unsigned count) {
    bool front=false, back=false;
    for (unsigned i=0;i<count;++i) {
        const auto& c=vertices[i].RGBAQ;
        if (c.A>1 || c.R!=c.G || c.R!=c.B) return false;
        if (c.R==255) front=true;
        else if (c.R==8) back=true;
        else return false;
    }
    return front && back;
}

template<class Quad>
inline bool screenPacket(const Quad* packet,unsigned n) {
    if (!n) return false;
    const unsigned q=unsigned(packet[1].half[1]);
    if (q!=0x3f800000 && q!=0x40000000) return false;
    for (unsigned j=1;j<n;++j)
        if (unsigned(packet[1+j*3].half[1])!=q) return false;
    return true;
}
struct Scene {
    std::vector<gpu::Vertex> directional[2];
    gpu::ShadowUpload upload;
    bool projected=false;
    static constexpr float cascadeSpan(int cascade) {return cascade?92.f:28.f;}
    Vec origin(int cascade) const {
        const float span=cascadeSpan(cascade);
        Vec center=pose.eye+pose.forward*(cascade?31.f:10.f);
        auto snap=[&](Vec axis) {return std::round(center.dot(axis)*512/span)*span/512;};
        return {snap(across),snap(along),center.dot(sun)};
    }
    std::vector<gpu::Face> characters;
    bool foot=false;
    Pose pose{};
    gpu::Geometry mesh;
    DepthMap close{512,28},farther{384,92};
    Cube cube;
    Lamp lamps[8]{},next[8]{};
    unsigned count=0,pending=0,lit=0,blocked=0,local=0,occluded=0;
    bool maps=true,lights=true;
    render::Worker casters;
    void projectCascades() {
        for (int i=0;i<2;++i) {
            mesh.upload.swap(directional[i]);
            mesh.projectSun(origin(i),cascadeSpan(i));
            mesh.upload.swap(directional[i]);
        }
    }
    Scene() {
        auto on=[](const char* key){const char* v=std::getenv(key);return !v || std::strcmp(v,"0");};
        maps=on("CTTR_MAPS");
        lights=on("CTTR_LAMPS");
    }
    void emit(Vec pos,Vec color,float radius) {
        if (!lights || pending>=8 || !((pos-pose.eye).dot(pos-pose.eye)<10000)) return;
        next[pending++]={pos,color,std::clamp(radius,2.f,14.f)};
    }
    template<class Frame> void prepare(const Frame& frame,bool parallel=false) {
        projected=false;
        upload={};
        static bool reported=false;
        if (lit && (view().trace || !reported))
            std::fprintf(stderr,"[world] eye=%.3f,%.3f,%.3f projection=%.4f,%.4f casters=%d,%d lights=%u vertices=%u shadowed=%u local=%u occluded=%u\n",
                pose.eye.x,pose.eye.y,pose.eye.z,pose.fx,pose.fy,close.faces,farther.faces,count,lit,blocked,local,occluded);
        if (lit) reported=true;
        characters.clear();
        foot=frame.pose.fx && !std::strncmp(frame.pose.level,"onfoot_",7);
        if (!worldMode() && !foot) {pose={};return;}
        auto travel=frame.pose.eye-pose.eye;
        count=travel.dot(travel)<100 && pose.forward.dot(frame.pose.forward)>.8f ? pending:0;
        std::copy_n(next,count,lamps);
        pending=lit=blocked=local=occluded=0;
        if (gpu::enabled()) mesh.start(std::strcmp(pose.level,frame.pose.level)!=0 || !pose.fx || !frame.pose.fx || travel.dot(travel)>100 ||
                                     pose.forward.dot(frame.pose.forward)<.8f);
        pose=frame.pose;
        // The hardware draws have already passed through worldView when
        // we reconstruct a light or read the full-window depth surface.
        // build() below still reads the original half-height packets.
        if (pose.panel) {
            pose.fx*=2.f*online::raceAspect/view().ratio();
            pose.fy*=2.f;
        }
        if (!pose.fx || (!maps && !foot)) return;
        if (count) {
            auto power=[](Lamp l){return l.color.dot(l.color)*l.radius*l.radius;};
            for(unsigned i=1;i<count;i++) if (power(lamps[i])>power(lamps[0])) std::swap(lamps[0],lamps[i]);
            if (!gpu::enabled()) cube.begin(lamps[0]);
        }
        if (!gpu::enabled()) {
            close.clear(pose.eye+pose.forward*10);
            farther.clear(pose.eye+pose.forward*31);
        }
        // The opaque pass only needs pose and the new light queue. Build
        // casters and both sun maps from the immutable packet in parallel.
        // All device calls stay on the GS. Only the worker writes the slot.
        if (parallel && (foot || pose.race) && maps && worldMode() && gpu::enabled()) {
            projected=!gpu::projectOnDevice;
            if (!projected && gpu::acquireUpload) upload=gpu::acquireUpload();
            casters.start([this,&frame] {
                build(frame);
                if (projected) projectCascades();
                else upload.stage(mesh.faces,characters);
            });
        } else build(frame);
    }
    template<class Frame> void build(const Frame& frame) {
        const bool hardware=gpu::enabled(), world=worldMode();
        const bool scenery=world && maps;
        // Replay only complete VU packed STQ/RGBA/XYZF2 strips. ADC on the
        // third vertex suppresses the triangle, including strip restarts.
        bool actors=false;
        for(const auto& cmd:frame.commands) {
            if (!cmd.local) continue;
            if ((foot || pose.race) && volumePacket(frame,cmd)) {
                // In a race the rear-view pass follows the shadow mask.
                // Its vertices are in a different camera space.
                if (pose.race) break;
                actors=true;
            }
            if (!actors && (!world || (hardware && !scenery))) continue;
            if (cmd.path!=1 || cmd.count<10) continue;
            const auto* p=frame.data.data()+cmd.start;
            unsigned n=p[0].half[0]&32767;
            if (cmd.count!=1+3*n || (p[0].half[1]&0xfff)!=0x412 || (p[0].half[0]>>60)!=3) continue;
            if (screenPacket(p,n)) continue;
            Vec a{},b{};
            int valid=0;
            for(unsigned i=0;i<n;i++) {
                const auto* v=p+1+3*i;
                auto xy=v[2].half[0],zf=v[2].half[1];
                float q=std::bit_cast<float>(unsigned(v[0].half[1]));
                // Exclude HUD, distant sky, fades and translucent effects.
                if (!(q>.009f && q<1.f) || ((v[1].half[1]>>32)&255)!=128) {valid=0;continue;}
                Vec c=frame.pose.position(int(xy&65535)-32768,int((xy>>32)&65535)-frame.pose.centerY(),q);
                if (++valid>=3 && !(zf&(1ull<<47))) {
                    if (actors && characters.size()<32768) characters.push_back({a,b,c});
                    if (hardware) {
                        if (!actors) mesh.add(a,b,c);
                    }
                    else {
                        close.triangle(a,b,c);
                        farther.triangle(a,b,c);
                        if (count) cube.triangle(a,b,c);
                    }
                }
                a=b;b=c;
            }
        }
        if (hardware && scenery) mesh.finish(pose);
    }
    Vec shade(Vec p, Vec normal) {
        ++lit;
        Vec n=normal.unit();
        if (n.dot(pose.eye-p)<0) n=n*(-1);
        float diffuse=std::max(0.f,n.dot(sun));
        float shadow=0;
        if (maps) {
            float a,b;
            float bias=1.1f+2.4f*(1-diffuse);
            shadow=close.coverage(p,bias,a)*a;
            if (a<1) {
                float far=farther.coverage(p,bias,b);
                shadow+=far*b*(1-a);
            }
            if (shadow>.1f) ++blocked;
        }
        // Modest warm sunlight over the baked vertex colors. Keep the
        // existing palette in shade and avoid sharp lighting bands.
        float key=lights ? diffuse*(1-shadow)*.075f:0;
        Vec gain=Vec{1,.94f,.81f}*key-Vec{.105f,.097f,.08f}*shadow;
        for(unsigned i=0;i<count;i++) {
            const auto& l=lamps[i];
            Vec d=l.pos-p;
            float dist=d.dot(d), w=1-dist/(l.radius*l.radius);
            if (w<=0) continue;
            float lambert=std::max(0.f,n.dot(d)/std::sqrt(dist+.001f));
            if (!i && maps) {
                float cover=cube.coverage(p);
                if (cover>.1f) ++occluded;
                w*=1-.75f*cover;
            }
            gain=gain+l.color*(w*w*(.045f+.24f*lambert));
            ++local;
        }
        return gain;
    }
};
inline Scene& scene() { static Scene state; return state; }
}
