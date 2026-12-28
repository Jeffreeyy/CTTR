#pragma once
#include "view.hpp"
#include "pc_input.hpp"
#include <cmath>

namespace cttr {
inline unsigned cameraOwner=0;
inline bool worldMode() {
    static bool on=[] {
        auto s=std::getenv("CTTR_WORLD"), r=std::getenv("CTTR_RENDER");
        return s && r && !std::strcmp(s,"1") && !std::strcmp(r,"1");
    }();
    return on;
}
inline bool captureCamera() {
    static const bool geometry=[] {
        auto s=std::getenv("CTTR_GEOMETRY");
        return view().width && s && !std::strcmp(s,"1");
    }();
    return worldMode() || geometry;
}
struct Vec {
    float x,y,z;
    Vec operator+(Vec v)const{return {x+v.x,y+v.y,z+v.z};}
    Vec operator-(Vec v)const{return {x-v.x,y-v.y,z-v.z};}
    Vec operator*(float f)const{return {x*f,y*f,z*f};}
    float dot(Vec v)const{return x*v.x+y*v.y+z*v.z;}
    Vec cross(Vec v)const{return {y*v.z-z*v.y,z*v.x-x*v.z,x*v.y-y*v.x};}
    Vec unit()const {auto n=dot(*this);return n>1e-14f ? *this*(1.f/std::sqrt(n)):Vec{};}
};
struct Actor {
    unsigned id;
    bool kart;
    Vec center,right,up,forward;
    // Pelvis, spine, neck, nose, jaw, ears, paired arm and leg chains.
    // Bind-space landmarks are copied with the pose, never EE pointers.
    static constexpr unsigned joints=23;
    Vec joint[joints]{},wheel[5]{},axle[5]{};
    unsigned wheelCount=0;
    bool animated=false;
    Vec point(Vec v) const {return center+right*v.x+up*v.y+forward*v.z;}
    Vec relative(Vec v) const {
        Vec q=v-center;
        return {q.dot(right),q.dot(up),q.dot(forward)};
    }
};
struct Pose {
    Vec right,up,forward,eye;
    float fx,fy;
    char level[32]{};
    bool race=false,merging=false;
    unsigned count=0;
    Actor actors[16]{};
    const Actor* find(unsigned id) const {
        for(unsigned i=0;i<count;++i) if(actors[i].id==id) return actors+i;
        return nullptr;
    }
    void interpolateActors(const Pose& prev,float t=.5f) {
        auto blend=[t](Vec a,Vec b){return a*t+b*(1-t);};
        for(unsigned i=0;i<count;++i) {
            auto& a=actors[i];
            auto b=prev.find(a.id);
            if(!b || b->kart!=a.kart || a.forward.dot(b->forward)<.5f) continue;
            Vec d=b->center-a.center;
            if(d.dot(d)>64) continue;
            if(a.animated && b->animated) {
                for(unsigned j=0;j<Actor::joints;++j)
                    a.joint[j]=blend(a.joint[j],b->joint[j]);
            }
            if(a.wheelCount==b->wheelCount) for(unsigned j=0;j<a.wheelCount;++j) {
                a.wheel[j]=blend(a.wheel[j],b->wheel[j]);
                a.axle[j]=blend(a.axle[j],b->axle[j]).unit();
            }
            a.center=a.center+d*(1-t);
            a.forward=blend(a.forward,b->forward).unit();
            a.right=blend(a.up,b->up).cross(a.forward).unit();
            a.up=a.forward.cross(a.right);
        }
    }
    Vec position(float x,float y,float q)const {
        return eye+(forward+right*(x/(5120.f*fx))-up*(y/(3584.f*fy)))*(1.f/q);
    }
};
inline thread_local Pose drawingPose{};
#include "actors.hpp"
inline Pose snapshot(const unsigned char* ram) {
    if (!captureCamera() || !cameraOwner || cameraOwner>0x1ffff00) return {};
    unsigned p=0,vt=0;
    std::memcpy(&p,ram+cameraOwner+124,4);
    if (!p || p>0x1ffff00) return {};
    std::memcpy(&vt,ram+p,4);
    if (vt!=0x578330) return {};
    Pose o{};
    std::memcpy(&o.fx,ram+p+0x28,8);
    std::memcpy(&o.right,ram+p+0x90,12);
    std::memcpy(&o.up,ram+p+0xa0,12);
    std::memcpy(&o.forward,ram+p+0xb0,12);
    std::memcpy(&o.eye,ram+p+0xc0,12);
    if (!(o.fx>.05f && o.fx<20 && o.fy>.05f && o.fy<20 &&
          o.eye.dot(o.eye)<1e10f && std::abs(o.right.cross(o.up).dot(o.forward)-1)<.01f)) return {};
    // Read the active track path on the EE thread. Only the validated ID
    // travels with the camera, never a pointer into game memory.
    static unsigned offset=0,retry=0;
    auto read=[&](unsigned at) {
        auto path=reinterpret_cast<const char*>(ram+at);
        if (std::memcmp(path,"art/levels/",11)) return false;
        path+=11;
        unsigned n=0;
        while (n<sizeof(o.level) && ((path[n]>='a' && path[n]<='z') ||
               (path[n]>='0' && path[n]<='9') || path[n]=='_')) ++n;
        if (!n || n==sizeof(o.level) || std::memcmp(path+n,"/track_english.p3d",19)) return false;
        std::memcpy(o.level,path,n);
        return true;
    };
    if (!offset || !read(offset)) {
        offset=0;
        if (retry) --retry;
        else {
            for (unsigned i=0x700000;i<0x850000;++i)
                if (ram[i]=='a' && read(i)) {offset=i;break;}
            // One snapshot per field. Retry after the same 15 fields
            // as when both present and vblank captured the scene.
            if (!offset) retry=14;
        }
    }
    // Carry the phase with the display list. The window can already be
    // receiving gunner input when the GS finishes the last merge picture.
    o.race=input::levelMode(o.level)==input::Mode::race;
    o.merging=o.race && input::playerRaceState(ram).phase==3;
    if (!worldMode() && !o.race) return o;
    static ActorRegistry registry;
    if (*o.level) registry.capture(ram,o);
    return o;
}
}
