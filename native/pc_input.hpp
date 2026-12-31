#pragma once
#include "../player/host/grid.hpp"
#include <algorithm>
#include <atomic>
#include <bit>
#include <cstdio>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string_view>

namespace cttr::input {
enum class Mode { menus, foot, race, splitRace };
inline std::atomic<Mode> current{Mode::menus};
inline bool driving(Mode mode) {return mode==Mode::race || mode==Mode::splitRace;}

inline Mode levelMode(std::string_view name) {
    if (name.starts_with("onfoot_")) return Mode::foot;
    if (name=="bonus1_arena" || name=="fairy_A_arena" || name=="fairy_B_arena" ||
        name=="fairy_a_arena" || name=="fairy_b_arena") return Mode::race;
    for (auto theme:{"adventure","dino","egypt","fairy","solar"}) {
        if (!name.starts_with(theme)) continue;
        auto id=name.substr(std::strlen(theme));
        if (id=="1" || id=="2" || id=="3" || id=="_arena") return Mode::race;
    }
    return Mode::menus;
}

// SLUS_211.91 keeps the active archive's track entry in the level directory.
// Only the EE thread reads guest data. Publish a value, never a guest address.
inline Mode classify(const unsigned char* text) {
    constexpr std::string_view prefix="art/levels/";
    if (std::memcmp(text,prefix.data(),prefix.size())) return Mode::menus;
    std::string_view name(reinterpret_cast<const char*>(text)+prefix.size(),52);
    const auto slash=name.find('/');
    if (slash==name.npos) return Mode::menus;
    const auto file=name.substr(slash);
    const auto mode=levelMode(name.substr(0,slash));
    if (file.starts_with("/track_english.p3d") || file.starts_with("/track_english_TS.p3d")) return mode;
    // Split-screen archives use lighter track meshes. They share the
    // driving controls, but position both players' HUDs on one canvas.
    if (mode==Mode::race && (file.starts_with("/track_english_low_poly.p3d") ||
                             file.starts_with("/track_english_TS_low_poly.p3d"))) return Mode::splitRace;
    return Mode::menus;
}
struct Level {
    unsigned offset=0,wait=0;
    Mode read(const unsigned char* ram) {
        if (offset) {
            Mode m=classify(ram+offset);
            if (m!=Mode::menus) return m;
            offset=0;
        }
        if (wait) { --wait; return Mode::menus; }
        constexpr unsigned start=0x700000,end=0x850000;
        for (auto p=ram+start;p<ram+end;++p) {
            p=static_cast<const unsigned char*>(std::memchr(p,'a',ram+end-p));
            if (!p) break;
            Mode m=classify(p);
            if (m!=Mode::menus) { offset=unsigned(p-ram); return m; }
        }
        wait=11;
        return Mode::menus;
    }
};
// SLUS_211.91 RequirementIsGunner (0x132410). Like the guest's
// player lookup at 0x14bd28, skip AI entries before testing player one.
inline std::atomic<bool> gunnerActive{false};
struct RaceState {
    unsigned phase=0;
    bool gunner=false;
};
// Offline player one is the first human. Online the grid index, including
// seats without a local camera, identifies the person controlling the turret.
inline constexpr unsigned firstHuman=~0u;
inline unsigned localSeat=firstHuman; // EE thread only
inline RaceState playerRaceState(const unsigned char* ram,unsigned turret=0,unsigned seat=firstHuman) {
    auto word=[&](unsigned at) {
        unsigned value;
        std::memcpy(&value,ram+at,4);
        return value;
    };
    auto valid=[](unsigned p){return p>=0x600000 && p<=0x1fffe00 && !(p&3);};
    const unsigned roster=word(0x50d8f0);
    if (!valid(roster)) return {};
    const unsigned count=word(roster+0x190);
    if (count>0x180/4) return {};
    for (unsigned i=seat==firstHuman?0:seat;i<count;++i) {
        const unsigned racer=word(roster+0x10+4*i);
        if (!valid(racer) || word(racer)!=0x53ad10) return {};
        if (!word(racer+0x18)) {
            if (seat!=firstHuman) return {};
            continue;
        }
        if (turret) {
            const unsigned car=word(racer+0x1c);
            if (!valid(turret) || !valid(car) || car>0x1fffdf0 || word(car+0x20c)!=turret ||
                word(turret+0x24)!=racer || word(turret+0x28)!=car) return {};
        }
        const unsigned clash=word(racer+0xf4), role=word(racer+0x14);
        if (!valid(clash) || !valid(role)) return {};
        const unsigned state=word(clash+0x48);
        return {state,(state==4 || state==6 || state==7) && word(role+0x24)!=0};
    }
    return {};
}
inline RaceState localRaceState(const unsigned char* ram) {
    return playerRaceState(ram,0,localSeat);
}
// Mouse counts are angular displacement. Consume them on the EE thread
// after the game has accelerated the pad axes, before yaw wrap/pitch clamp.
struct AimAxes {
    std::atomic<float> yaw{},pitch{};
    std::atomic<bool> active{};
    void release() { active=false; yaw=0; pitch=0; }
};
struct TurretMouse : AimAxes {
    void stick(int x,int y) {
        // A connected pad can sit a few counts off center. Only hand
        // control back on a deliberate stick or mapped direction press.
        if (active && std::max(std::abs(x-128),std::abs(y-128))>24) release();
    }
    void move(double x,double y,double speed,int inverted) {
        if (!x && !y) return;
        const float k=float(speed)*.001f;
        yaw.fetch_add(float(x)*k*(inverted&1?-1:1));
        pitch.fetch_add(float(y)*k*(inverted&2?1:-1));
        active=true;
    }
    // The local mouse is sampled once per numbered input, not per video
    // field. Use the two stick pairs for signed ten-thousandths of a radian.
    // SDL sends 255 for an idle or digital trigger and at least 1 for an
    // analog press. Replace one full byte with zero as a reversible tag.
    // Two zero bytes remain reserved for an empty or disconnected pad.
    static constexpr std::uint64_t l2=0xff0000, r2=0xff000000;
    std::uint64_t sample(std::uint64_t pad) {
        if (!active || !gunnerActive) return pad;
        const auto tag=(pad&l2)==l2?l2:r2;
        if ((pad&tag)!=tag) {
            release(); // Two analog triggers in use, stay on the controller.
            return pad;
        }
        const auto pack=[](float f) {
            return std::uint64_t(std::uint16_t(std::clamp(std::lround(10000.f*f),-32767L,32767L)));
        };
        const auto x=pack(std::remainder(yaw.exchange(0),6.28318530718f));
        const auto y=pack(pitch.exchange(0));
        return (pad&0xffffffffull&~tag)|(x<<32)|(y<<48);
    }
    // Both the sender and every other machine apply the same delayed
    // sample. Neutralize the encoded stick bytes before game input reads.
    AimAxes seats[online::capacity]{};
    void replay(online::Pads& pads) {
        for (unsigned i=0;i<pads.size();++i) {
            auto& aim=seats[i];
            auto& pad=pads[i];
            if (bool(pad&l2)==bool(pad&r2)) {
                aim.release();
                continue;
            }
            aim.yaw=std::int16_t(pad>>32)*.0001f;
            aim.pitch=std::int16_t(pad>>48)*.0001f;
            aim.active=true;
            pad=(pad&0xffffffffull)|((pad&l2)?r2:l2)|0x8080808000000000ull;
        }
    }
    AimAxes* owner(const unsigned char* ram,unsigned base) {
        if (!base) return nullptr;
        if (localSeat==firstHuman)
            return active && gunnerActive && playerRaceState(ram,base).gunner ? this : nullptr;
        for (unsigned i=0;i<online::capacity;++i)
            if (seats[i].active && playerRaceState(ram,base,i).gunner) return &seats[i];
        return nullptr;
    }
    // The guest skips pitch updates on neutral input. Only open this
    // branch when there is mouse motion to apply before the pitch clamp.
    unsigned pitchTest(const unsigned char* ram,unsigned base,unsigned pad) {
        auto* aim=owner(ram,base);
        if (!aim) return pad;
        return aim->pitch.load() ? std::bit_cast<unsigned>(1.f) : 0u;
    }
    void apply(unsigned char* ram,unsigned base,unsigned& delta,bool vertical,bool range=false) {
        auto* aim=owner(ram,base);
        if (!aim) return;
        // The pad delta already includes the game's response curve.
        // Replace it and hold aim through a stationary mouse, including
        // the one-second idle test at 0x2c5f98 immediately after yaw.
        const float angle=(vertical?aim->pitch:aim->yaw).exchange(0);
        // Drop weapons subtract the distance delta and clamp to 3..50.
        // A 90-degree vertical sweep covers the entire targeting range.
        delta=std::bit_cast<unsigned>(range ? -angle*(47.f/1.570796327f) : angle);
        std::memset(ram+base+0xfc,0,4);
        static const bool trace=std::getenv("CTTR_ORBIT_TRACE")!=nullptr;
        if (trace && angle) std::fprintf(stderr,"[turret] %s=%.6f seat=%u\n",range?"range":vertical?"pitch":"yaw",
                                        std::bit_cast<float>(delta),aim==this?1u:unsigned(aim-seats)+1);
    }
};
inline TurretMouse turretMouse;
inline void update(const unsigned char* ram,bool interactive,unsigned seat=firstHuman) {
    localSeat=seat;
    static const bool enabled=[]{
        const char* dir=std::getenv("CTTR_PC_CONTROLS");
        return (dir && *dir) || std::getenv("CTTR_VIEW")!=nullptr;
    }();
    // The F1 and Guide shortcuts also need to recognize gameplay when
    // using the legacy keyboard layout without a custom viewport.
    if (!enabled && !interactive) return;
    static Level level;
    const Mode mode=level.read(ram);
    current.store(mode,std::memory_order_relaxed);
    if (!enabled) return;
    const bool gunner=driving(mode) && localRaceState(ram).gunner;
    if (!gunner) turretMouse.release();
    gunnerActive.store(gunner,std::memory_order_relaxed);
}

// Integrate relative motion in original game updates. SDL can poll several
// times per refresh and the platform camera samples only every other refresh.
struct Mouse {
    double dx=0,dy=0;
    std::uint64_t last=0;
    bool started=false;
    std::uint8_t x=128,y=128;
    void reset(){*this={};}
    void move(int horizontal,int vertical) {
        dx=std::clamp(dx+horizontal,-4096.,4096.);
        dy=std::clamp(dy+vertical,-4096.,4096.);
    }
    void sample(std::uint64_t frame,double speed,double dead,int invert) {
        if (started && frame<last) reset();
        if (started && frame-last<2) return;
        // Start a two-refresh hold on the first movement, including short flicks.
        if (dx==0 && dy==0) {x=y=128; started=false; return;}
        started=true;
        last=frame;
        const double r=std::hypot(dx,dy);
        const double radius=std::min(128.,128.*dead+speed*r);
        auto axis=[&](double value,int bit) {
            double displacement=radius*value/r;
            if (invert&bit) displacement=-displacement;
            return std::uint8_t(std::clamp(std::lround(128.+displacement),0L,255L));
        };
        x=axis(dx,1);
        y=axis(dy,2);
        dx=dy=0;
    }
};
}
