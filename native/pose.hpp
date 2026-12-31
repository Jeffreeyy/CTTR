#pragma once
#include "view.hpp"
#include "pc_input.hpp"
#include "orbit.hpp"
#include <cmath>

namespace cttr {
// The EE submits the upper camera followed by the lower camera. Both
// setters run on the game thread, well before the copied display list
// reaches the drawing thread. Pick the host's first or guest's last.
struct CameraSelection {
    unsigned owner=0, panel=0;
    std::uint64_t field=UINT64_MAX;
    void submit(unsigned object,unsigned half,std::uint64_t stamp) {
        if (half==1 && panel==1 && field==stamp) return;
        owner=object;
        panel=half;
        field=stamp;
    }
};
inline CameraSelection cameraSelection;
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
    static constexpr unsigned maxWheels=6;
    Vec joint[joints]{},wheel[maxWheels]{},axle[maxWheels]{};
    unsigned wheelCount=0;
    bool animated=false;
    Vec point(Vec v) const {return center+right*v.x+up*v.y+forward*v.z;}
    Vec relative(Vec v) const {
        Vec q=v-center;
        return {q.dot(right),q.dot(up),q.dot(forward)};
    }
    // Keep an entire tire strip on its suspension when rotation moves
    // the tread farther than a reliable UV match can follow.
    int wheelAt(Vec v) const {
        int best=-1;
        float distance=1;
        for(unsigned j=0;j<wheelCount;++j) {
            const auto d=v-wheel[j];
            const float side=d.dot(axle[j]);
            const float radius=wheelCount==5 && j==4?.94f:.71f;
            if(std::abs(side)>.39f || d.dot(d)-side*side>radius*radius) continue;
            if(d.dot(d)<distance) {best=int(j);distance=d.dot(d);}
        }
        return best;
    }
};
struct Pose {
    Vec right,up,forward,eye;
    float fx,fy;
    char level[32]{};
    bool race=false,merging=false;
    // Packet coordinates are centered in a half-height scissor. Keep the
    // unexpanded projection while reconstructing and resampling the list.
    unsigned panel=0;
    int centerY() const { return 32768+(panel==1?-1792:panel==2?1792:0); }
    unsigned count=0;
    Actor actors[16]{};
    // Sampled by the game thread, alongside the exact camera that was
    // submitted. The render thread never reads the live mouse accumulator.
    unsigned mouseCamera=0;
    bool mousePan=false;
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
// A quick mouse orbit can turn through the normal cut threshold in a
// single game picture. Verify that both views look at the same pivot.
// A camera switch, lens change or teleport must still start a new pair.
struct OrbitArc {
    float radius=0,yaw=0;
    static OrbitArc fit(const Pose& a,const Pose& b) {
        if (!b.mousePan || !b.mouseCamera || a.mouseCamera!=b.mouseCamera || a.race || b.race ||
            std::strncmp(b.level,"onfoot_",7) || std::strcmp(a.level,b.level) ||
            !a.fx || !a.fy || std::abs(b.fx/a.fx-1)>.02f || std::abs(b.fy/a.fy-1)>.02f)
            return {};
        const Vec change=b.forward-a.forward,travel=b.eye-a.eye;
        const float turn=change.dot(change);
        if (turn<.04f || turn>1.3f || a.up.dot(b.up)<.55f) return {};
        const float r=-travel.dot(change)/turn;
        const auto drift=travel+change*r;
        if (!(r>1 && r<36 && drift.dot(drift)<2.25f)) return {};
        const float yaw=std::atan2(a.forward.cross(b.forward).y,
                                   a.forward.x*b.forward.x+a.forward.z*b.forward.z);
        if (std::abs(yaw)>1.3f) return {};
        return {r,yaw};
    }
    void sample(Pose& out,const Pose& a,const Pose& b,float t) const {
        auto rotate=[](Vec v,float angle) {
            const float s=std::sin(angle),c=std::cos(angle);
            return Vec{c*v.x+s*v.z,v.y,c*v.z-s*v.x};
        };
        auto axis=[&](Vec x,Vec y) {
            return (rotate(x,yaw*t)*(1-t)+rotate(y,yaw*(t-1))*t).unit();
        };
        out.forward=axis(a.forward,b.forward);
        out.right=axis(a.up,b.up).cross(out.forward).unit();
        out.up=out.forward.cross(out.right);
        out.eye=(a.eye+a.forward*radius)*(1-t)+(b.eye+b.forward*radius)*t-out.forward*radius;
        out.fx=a.fx*(1-t)+b.fx*t;
        out.fy=a.fy*(1-t)+b.fy*t;
    }
};
inline thread_local Pose drawingPose{};
#include "actors.hpp"
inline Pose snapshot(const unsigned char* ram) {
    const unsigned cameraOwner=cameraSelection.owner;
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
               (path[n]>='0' && path[n]<='9') || path[n]=='_' || path[n]=='A' || path[n]=='B')) ++n;
        if (!n || n==sizeof(o.level)) return false;
        if (cameraSelection.panel) {
            if (input::classify(ram+at)!=input::Mode::splitRace) return false;
            o.panel=cameraSelection.panel;
            o.fy*=.5f;
        } else if (std::memcmp(path+n,"/track_english.p3d",19)) return false;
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
    // Do not reconstruct a mixed scene while the archive is changing.
    if (cameraSelection.panel && !o.panel) return {};
    // Carry the phase with the display list. The window can already be
    // receiving gunner input when the GS finishes the last merge picture.
    o.race=input::levelMode(o.level)==input::Mode::race;
    if (input::orbit.active.load() && input::orbit.seen==input::orbit.generation.load()) {
        o.mouseCamera=input::orbit.owner;
        o.mousePan=input::orbit.fast!=0;
    }
    o.merging=o.race && input::localRaceState(ram).phase==3;
    if (!worldMode() && !o.race) return o;
    static ActorRegistry registry;
    if (*o.level) registry.capture(ram,o);
    return o;
}
}
