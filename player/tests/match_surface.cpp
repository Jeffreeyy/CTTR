#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include "match_surface.hpp"
#include <cassert>

// Keep the owner hidden. Test the actual Win32 style, parent, client size
// and visibility bit, including a second match on the same SDL window.
int main() {
    using namespace cttr::online;
    SDL_SetMainReady();
    assert(SDL_Init(SDL_INIT_VIDEO)==0);
    auto* player=SDL_CreateWindow("Player",0,0,1280,720,SDL_WINDOW_HIDDEN|SDL_WINDOW_RESIZABLE);
    assert(player);
    const auto owner=windowHandle(player);
    assert(owner && GetAncestor(owner,GA_ROOT)==owner);
    for (int i=0;i<2;++i) {
        Race race;
        race.parent=GetCurrentProcessId();
        race.ownerWindow=reinterpret_cast<std::uintptr_t>(owner);
        auto* match=SDL_CreateWindow("Surface",0,0,800,600,surfaceFlags);
        assert(match);
        const auto child=windowHandle(match);
        MatchSurface surface;
        assert(surface.attach(race,match));
        auto check=[&](unsigned stage,bool visible) {
            race.stage=stage;
            surface.update(race,match);
            const auto style=GetWindowLongPtrW(child,GWL_STYLE);
            assert((style&WS_CHILD) && !(style&(WS_CAPTION|WS_POPUP|WS_THICKFRAME)));
            assert(GetParent(child)==owner && GetAncestor(child,GA_ROOT)==owner);
            assert(bool(style&WS_VISIBLE)==visible && race.surfaceVisible==visible);
            RECT area{},target{};
            assert(GetClientRect(child,&area) && GetClientRect(owner,&target));
            std::fprintf(stderr,"stage %u surface %ldx%ld owner %ldx%ld\n",
                         stage,area.right,area.bottom,target.right,target.bottom);
            assert(EqualRect(&area,&target));
        };
        check(Race::boot,false);
        check(Race::browser,false);
        race.local.push({});
        race.remote.push({});
        check(Race::browser,true);
        check(Race::loading,false);
        SDL_SetWindowSize(player,1100+i*50,650);
        check(Race::playing,true);
        race.controlsOpen=true;
        check(Race::playing,false);
        race.controlsOpen=false;
        check(Race::playing,true);
        SDL_DestroyWindow(match);
        assert(IsWindow(owner) && !IsWindow(child) && windowHandle(player)==owner);
    }
    SDL_DestroyWindow(player);
    SDL_Quit();
}
