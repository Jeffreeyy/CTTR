#pragma once
#include "controllers.hpp"
#include "input_glyph.hpp"
#include "live.hpp"
#include "display.hpp"
#include "view.hpp"
#include <sstream>

namespace cttr::ui {
inline Device device=Device::keyboard;
inline int activePad=0;
inline Device padDevice[4]={Device::positions,Device::positions,Device::positions,Device::positions};
inline bool padLabels[4]{}, outline=false;
inline int player=0, players=2, contrast=0, pauseAway=0, prompts=0, savedHud=0;
inline bool native=false, postAvailable=false, profile=false, dirty=false, hudLocked=false;
inline int savedSync=-1,savedUncap=-1;
inline bool geometry=false, rateOverride=false;
inline int launchPost=0,savedPost=-1,savedBase=-1;
inline Controller saved[4];

// With no explicit frame limit, VSync can use the monitor's full refresh
// rate. A saved 60 FPS choice or a launcher override stays independent.
inline void setVSync(bool enabled) {
    display::vsync=enabled;
    if (geometry && savedUncap<0 && !rateOverride) display::uncapped=enabled;
}

inline int postMask() {
    int selection=live::post.load();
    return selection<0 ? launchPost : selection;
}
inline Device style(Device type) {
    return pc(type) || !prompts ? type : families[prompts].device;
}
inline Device hints() { return style(device); }
inline glyph::Icon padIcon(Device type,int button,int port) {
    return glyph::pad(type,button,padLabels[port] && type==padDevice[port]);
}

inline void rememberPad() {
    if (!profile) {
        saved[player]=controllers[player];
        dirty=true;
    }
}

inline std::string serialize() {
    std::ostringstream s;
    s<<"CTTR1 "<<live::volume.load()<<' '<<contrast<<' '<<pauseAway<<' '<<prompts<<' '<<savedHud<<'\n';
    for (const auto& c:saved)
        s<<c.dead[0]<<' '<<c.dead[1]<<' '<<c.sensitivity[0]<<' '<<c.sensitivity[1]<<' '
         <<c.invert[0]<<' '<<c.invert[1]<<' '<<c.trigger<<' '<<c.rumble<<'\n';
    for (int i=0;i<4;i++) {
        s<<"PAD "<<i;
        for (auto bit:saved[i].binding) s<<' '<<bit;
        s<<'\n';
    }
    if(savedPost>=0) s<<"POST "<<savedBase<<' '<<savedPost<<'\n';
    if(savedSync>=0 || savedUncap>=0) s<<"DISPLAY "<<savedSync<<' '<<savedUncap<<'\n';
    s<<"OUTLINE "<<int(outline)<<'\n';
    return s.str();
}
inline bool restore(std::istream& s) {
    std::string tag;
    int volume,high,pause,style,hud;
    if (!(s>>tag>>volume>>high>>pause>>style>>hud) || tag!="CTTR1" || volume<0 || volume>100 ||
        high<0 || high>1 || pause<0 || pause>1 || style<0 || style>=familyCount || (hud && (hud<50 || hud>100))) return false;
    Controller next[4];
    for (auto& c:next) {
        if (!(s>>c.dead[0]>>c.dead[1]>>c.sensitivity[0]>>c.sensitivity[1]
               >>c.invert[0]>>c.invert[1]>>c.trigger>>c.rumble)) return false;
        for (int i=0;i<2;++i)
            if (c.dead[i]<0 || c.dead[i]>80 || c.sensitivity[i]<25 || c.sensitivity[i]>200 ||
                c.invert[i]<0 || c.invert[i]>1) return false;
        if (c.rumble<0 || c.rumble>100 || c.trigger < -1 || c.trigger>29490) return false;
    }
    int base=-1,mask=-1,sync=-1,uncap=-1,lineArt=-1;
    bool gotDisplay=false, gotPad[4]{};
    while (s>>tag) {
        if (tag=="PAD") {
            int index;
            if (!(s>>index) || index<0 || index>=4 || gotPad[index]) return false;
            gotPad[index]=true;
            for (auto& bit:next[index].binding) {
                unsigned value;
                if (!(s>>value) || value>32768 || (value && !std::has_single_bit(value))) return false;
                bit=std::uint16_t(value);
            }
        } else if (tag=="OUTLINE" && lineArt<0) {
            if (!(s>>lineArt) || lineArt<0 || lineArt>1) return false;
        } else if (tag=="POST" && base<0) {
            if (!(s>>base>>mask) || base<0 || base>15 || mask<0 || mask>15) return false;
        } else if (tag=="DISPLAY" && !gotDisplay) {
            if (!(s>>sync>>uncap) || sync< -1 || sync>1 || uncap< -1 || uncap>1) return false;
            gotDisplay=true;
        } else return false;
    }
    savedSync=sync; savedUncap=uncap; outline=lineArt==1;
    if(native && sync>=0) setVSync(sync!=0);
    if(native && geometry && uncap>=0) display::uncapped=uncap!=0;
    savedPost=mask; savedBase=base;
    if (postAvailable && base==launchPost) live::post=mask;
    live::volume=volume; contrast=high; pauseAway=pause; prompts=style; savedHud=hud;
    if (native && !hudLocked) live::hud=hud;
    std::copy_n(next,4,saved);
    if (!profile) std::copy_n(next,4,controllers);
    return true;
}
}
