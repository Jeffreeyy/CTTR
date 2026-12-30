#pragma once
#include <atomic>
#include <cmath>
#include <algorithm>
#include <cstdint>
#include <string_view>

namespace cttr::pause {
// EE thread. Publish only a complete, recognized page. A different page
// (including confirmation dialogs) must never inherit an outstanding click.
inline std::atomic<unsigned> page{};
inline constexpr int soundRow=3,settingsRow=5;
inline bool enabled(unsigned state,int row) { return ((state>>4)&(1u<<row))!=0; }
inline bool settingsSelected(unsigned state) {
    return (state&15)==settingsRow+1 && enabled(state,settingsRow);
}
// The game has seven physical entries. The PC lobby shares the native
// Preferences stop with Settings. Crossing between the two consumes one
// directional press, while the game still handles all its own entries.
inline std::atomic<bool> multiplayerFocus{};
struct RootCursor {
    int last=-1,held=0;
    bool consumed=false;
    bool step(unsigned state,int direction) {
        int row=int(state&15)-1;
        if (row!=last) {
            multiplayerFocus=settingsSelected(state) && last>=0 && last<settingsRow;
            last=row;
        }
        if (!state || !direction || direction!=held) {
            consumed=state && direction && settingsSelected(state) && (multiplayerFocus==(direction>0));
            if (consumed) multiplayerFocus=direction<0;
            held=direction;
        }
        return consumed;
    }
};
inline unsigned seen=0,available=0,selection=0,age=0;
inline void tick() {
    if (seen==255 && selection && (available & (1u<<(selection-1)))) {
        page=(available<<4)|selection;
        age=3;
    } else if (age && !--age) page=0;
    seen=available=selection=0;
}
inline int observe(std::u16string_view name,unsigned color) {
    constexpr std::u16string_view rows[]={u"Continue",u"Restart",u"MISSIONS",u"SOUND",
        u"SAVE GAME",u"PREFERENCES",u"Main Menu",u"Return to Park"};
    if (name==u"PAUSE") {seen|=128;return 7;}
    if (name.size()>14) return -1;
    for (unsigned i=0;i<8;i++) if (name==rows[i]) {
        unsigned row=std::min(i,6u);
        seen|=1u<<row;
        if (color==0xffffcc00u) selection=row+1;
        if (color==0xffffcc00u || color==0xffaa70aau) available|=1u<<row;
        return int(row);
    }
    return -1;
}
// SDL thread. Map through letterboxing and the original UI's 4:3 canvas.
// Leave space for the front-end board's existing Multiplayer title.
inline constexpr float boardOffset=.0734375f;
inline constexpr float rootTop=.526f,rootPitch=.044f;
inline int rootHit(int x,int y,int w,int h,float aspect) {
    const float height=std::min(float(h),float(w)/std::max(aspect,4.f/3));
    if (height<=0 || std::abs(x-w*.5f)>height*.325f) return -1;
    const float at=((y-h*.5f)/height*.75f+rootTop-.375f+.017f)/rootPitch+.5f;
    return at>=0 && at<8?int(at):-1;
}
inline int hit(int x,int y,int w,int h,float aspect,bool board=false) {
    if (h<=0 || w<=0 || aspect<=0) return -1;
    float height=std::min(float(h),float(w)/std::max(aspect,4.f/3));
    if (std::abs(x-w*.5f)>height*.325f) return -1;
    float at=((y-h*.5f)/height+.245f-(board?boardOffset*4/3:0.f))*15.f;
    return at>=0 && at<7 ? int(at) : -1;
}
// Shortcuts request a real Start press, then wait for the pause screen.
// Never dispatch settings or confirm a row on an unrelated screen.
struct Shortcut {
    enum Target { none, utilities, bindings, resume };
    Target target=none;
    std::uint64_t since=0,first=0;
    bool sent=false;
    void request(Target t,std::uint64_t now) {
        target=t;
        since=now;
        sent=false;
    }
    bool pulse(std::uint64_t now) {
        if (!target || now<since || now-since>30) return false;
        if (!sent) { first=now; sent=true; }
        return now>=first && now-first<3;
    }
    Target update(unsigned state,std::uint64_t now) {
        if (target==none) return none;
        if (now<since || now-since>120) { target=none; return none; }
        if (target==resume) {
            if (!state || (sent && now-first>=3)) target=none;
            return none;
        }
        if (!state) return none;
        const Target next=target;
        target=none;
        return next;
    }
};
enum class Action { none, up, down, confirm };
struct Pointer {
    int target=-1,from=-1;
    unsigned allowed=0;
    std::uint64_t since=0;
    Action pulse{};
    void cancel() {target=-1; pulse=Action::none;}
    void click(int row,unsigned state,std::uint64_t now) {
        cancel();
        if (row<0 || row>=7 || !((state>>4)&(1u<<row))) return;
        target=row;
        allowed=state>>4;
        from=-1;
        since=now;
    }
    Action sample(unsigned state,std::uint64_t now) {
        const int row=int(state&15)-1;
        if (target<0 || row<0 || (state>>4)!=allowed || now<since || now-since>22) {
            cancel();return Action::none;
        }
        if (pulse!=Action::none) {
            if (now-since<3) return pulse;
            if (pulse==Action::confirm) {cancel();return Action::none;}
            if (now-since<6 || row==from) return Action::none;
            if ((row-from)*(target-row)<0) {cancel();return Action::none;}
        }
        since=now;
        from=row;
        pulse=row==target?Action::confirm:row<target?Action::down:Action::up;
        return pulse;
    }
};
}
