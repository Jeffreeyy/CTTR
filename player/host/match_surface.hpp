#pragma once
#ifdef _WIN32
#include "race.hpp"
#include <SDL.h>
#include <SDL_syswm.h>

// SDL 2.32.10 is statically linked. Its Windows focus handler compares
// GetForegroundWindow() to the SDL HWND, which is never true for a child.
// Route actual Win32 keyboard focus through SDL's usual reset/event path.
extern "C" void SDL_SetKeyboardFocus(SDL_Window*);

namespace cttr::online {
// Start resizable, then remove the frame with WS_CHILD. SDL's borderless
// mode can pin the client area to the initial size in WM_NCCALCSIZE.
inline constexpr Uint32 surfaceFlags=SDL_WINDOW_HIDDEN|SDL_WINDOW_RESIZABLE|SDL_WINDOW_ALLOW_HIGHDPI;
inline HWND windowHandle(SDL_Window* window) {
    SDL_SysWMinfo info{};
    SDL_VERSION(&info.version);
    return SDL_GetWindowWMInfo(window,&info) && info.subsystem==SDL_SYSWM_WINDOWS
        ?info.info.win.window:nullptr;
}

class MatchSurface {
    HWND owner_=nullptr, surface_=nullptr;
    int width_=0,height_=0;
    bool visible_=false;

    bool fit(bool force=false) {
        RECT area{};
        if (!GetClientRect(owner_,&area)) return false;
        if (area.right<=0 || area.bottom<=0) return true; // minimized
        if (!force && width_==area.right && height_==area.bottom) return true;
        if (!SetWindowPos(surface_,HWND_TOP,0,0,area.right,area.bottom,
                          SWP_NOACTIVATE | (force?SWP_FRAMECHANGED:0))) return false;
        width_=area.right;
        height_=area.bottom;
        return true;
    }
public:
    bool attach(Race& race,SDL_Window* window) {
        if (!race.ownerWindow) return true; // noninteractive test harness
        owner_=reinterpret_cast<HWND>(race.ownerWindow);
        surface_=windowHandle(window);
        DWORD pid=0;
        if (!surface_ || !GetWindowThreadProcessId(owner_,&pid) || pid!=race.parent) return false;
        // Do this while SDL is still hidden, before creating the swap chain.
        SetWindowLongPtrW(surface_,GWL_STYLE,WS_CHILD|WS_CLIPSIBLINGS|WS_CLIPCHILDREN);
        SetWindowLongPtrW(surface_,GWL_EXSTYLE,WS_EX_NOPARENTNOTIFY);
        SetParent(surface_,owner_);
        if (GetParent(surface_)!=owner_ || !fit(true)) return false;
        race.surfaceWindow=reinterpret_cast<std::uintptr_t>(surface_);
        std::fprintf(stderr,"[race] embedded surface %p in player %p\n",surface_,owner_);
        return true;
    }

    void update(Race& race,SDL_Window* window) {
        if (!owner_) return;
        if (!fit()) { race.end(Race::failed); return; }
        const auto stage=race.stage.load();
        const bool show=(stage==Race::browser || stage==Race::playing) &&
                        !race.controlsOpen && race.available();
        if (show!=visible_) {
            visible_=show;
            if (show) {
                ShowWindow(surface_,SW_SHOWNOACTIVATE);
            } else {
                if (GetFocus()==surface_) SetFocus(owner_);
                ShowWindow(surface_,SW_HIDE);
            }
            race.surfaceVisible=show;
            std::fprintf(stderr,"[race] surface %s at field %u stage %u\n",
                         show?"visible":"covered",race.frame.load(),stage);
        }
        const bool active=show && GetForegroundWindow()==owner_ && !IsIconic(owner_);
        if (active && (!GetFocus() || GetFocus()==owner_)) SetFocus(surface_);
        const bool focus=active && GetFocus()==surface_;
        if (focus!=(SDL_GetKeyboardFocus()==window)) SDL_SetKeyboardFocus(focus?window:nullptr);
    }
};
}
#endif
