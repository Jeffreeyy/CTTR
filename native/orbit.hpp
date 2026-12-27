#pragma once
#include "pc_input.hpp"
#include <bit>
#include <cstdio>

namespace cttr::input {
// The window publishes counts. Only the EE thread owns the orbit and guest
// pointers. A paused or inactive camera must never bank motion for later.
struct Orbit {
    std::atomic<float> dx{},dy{};
    std::atomic<int> fov{},distance{100};
    std::atomic<bool> follow{true},active{false};
    std::atomic<unsigned> generation{};
    unsigned fast=0;
    unsigned seen=0,owner=0,age=0;
    float yaw=0,pitch=0;
    float liftRemaining=0;
    bool held=false;
    void release(){
        dx.store(0); dy.store(0); ++generation;
    }
    void move(double x,double y,double speed,int inverted) {
        const float k=float(speed)*.001f;
        dx.fetch_add(float(x)*k*(inverted&1?-1:1));
        dy.fetch_add(float(y)*k*(inverted&2?-1:1));
    }
    void tick(){
        if (fast) --fast;
        if (age<5 && ++age==5) { active=false; release(); held=false; fast=0; }
    }
    void apply(unsigned char* ram,unsigned base,unsigned& radius) {
        if(current.load()!=Mode::foot || (base&3) || base<0x100000 || base>0x1fffd00) return;
        auto get=[&](unsigned off){unsigned w;std::memcpy(&w,ram+base+off,4);return w;};
        if(get(0)!=0x557dc0) return; // OnFootCam, SLUS_211.91
        const float r=std::bit_cast<float>(radius);
        if (!(r>0 && r<100)) return;
        radius=std::bit_cast<unsigned>(r*(distance.load()*.01f));
        const auto id=generation.load();
        if (owner!=base || seen!=id) { held=false; fast=0; }
        owner=base; seen=id; age=0;
        active=true;
        const float x=dx.exchange(0), y=dy.exchange(0);
        if (!held && !x && !y) return;
        if (x || y) fast=8;
        const bool entering=!held;
        if(entering) {
            liftRemaining=0;
            yaw=std::bit_cast<float>(get(0x1dc));
            pitch=std::bit_cast<float>(get(0x1d8));
            if(!std::isfinite(yaw) || !std::isfinite(pitch)) return;
        }
        // The stock horizontal orbit runs through raised walkways and
        // pickups. Ease out of the stock pitch once on entering free look.
        // Ignore tiny vertical drift when deciding to cancel the lift.
        held=!follow.load();
        if (held && entering && x && std::abs(pitch-1.2f)<.0001f) liftRemaining=1;
        if (!held || std::abs(y)>.012f) liftRemaining=0;
        if (liftRemaining && x) {
            auto ease=[](float t){return t*t*(3.f-2.f*t);};
            // Advance with the mouse, never while the pointer is still.
            const float step=std::min(.125f,std::abs(x)/.15f);
            const float next=std::max(0.f,liftRemaining-step);
            pitch-=.30f*(ease(liftRemaining)-ease(next));
            liftRemaining=next;
        }
        yaw=std::remainder(yaw+x,6.283185307f);
        pitch=std::clamp(pitch+y,.30f,1.64f);
        auto put=[&](unsigned off,float v){std::memcpy(ram+base+off,&v,4);};
        put(0x1dc,yaw); put(0x1d8,pitch); put(0x1e0,pitch); put(0x1e4,0);
        static const bool trace=std::getenv("CTTR_ORBIT_TRACE")!=nullptr;
        if(trace && (x || y))
            std::fprintf(stderr,"[orbit] dx=%.6f dy=%.6f yaw=%.5f pitch=%.5f radius=%.3f\n",
                         x,y,yaw,pitch,std::bit_cast<float>(radius));
    }
    unsigned damping(unsigned base,unsigned original) const {
        // Ease back to the walking spring over six refreshes. A hard
        // switch changes camera velocity even when movement is constant.
        if (base!=owner || !fast || seen!=generation.load()) return original;
        const float normal=std::bit_cast<float>(original);
        if (!(normal>.065f)) return original;
        const float u=std::min(1.f,fast/6.f);
        return std::bit_cast<unsigned>(normal+(.065f-normal)*u*u*(3.f-2.f*u));
    }
    unsigned lens(unsigned original) const {
        const int angle=fov.load();
        const float value=std::bit_cast<float>(original);
        if (!angle || current.load()==Mode::menus || !(value>.35f && value<2.4f)) return original;
        // Offset the game lens, retaining scripted zoom and speed effects.
        return std::bit_cast<unsigned>(std::clamp(value+angle*.017453293f,.35f,2.4f));
    }
};
inline Orbit orbit;
}
