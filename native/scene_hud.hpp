#pragma once
#include <cstring>

namespace cttr {
// SLUS-21191. NISManager calls PlatformHudScreen::ShowSkip at 0x210fe8
// during playback and once with false at 0x211218 on completion, including
// a skip. Short scenes also get the latter call. Refresh the on-foot HUD
// here so normal completion does not depend on reopening the pause screen.
inline bool restoreSceneHud(unsigned char* ram,unsigned screen,unsigned showSkip) {
    auto valid=[](unsigned p) { return p>=0x600000 && p<=0x1fffe00 && !(p&3); };
    auto word=[&](unsigned p) { unsigned v; std::memcpy(&v,ram+p,4); return v; };
    if (showSkip || !valid(screen) || word(screen)!=0x55aa48 || word(screen+0x30)!=2)
        return false;

    // The director marks cleanup at +0x60. +0x6c distinguishes tutorials
    // that run over gameplay from scenes that take over the HUD.
    const unsigned director=word(0x512258);
    if (!valid(director) || word(director+0xc)!=0x5567c0 ||
        word(director+0x60)!=1 || word(director+0x6c)) return false;
    const unsigned script=word(director+0x54);
    if (!valid(script) || word(script)!=0x561b08 || word(script+0x10)) return false;

    // Respect the game's HUD switch. Only touch this screen's scene root
    // and the on-foot InteractionManager, never an individual child prompt.
    const unsigned ui=word(0x512b68), root=word(screen+0x14), map=word(0x50d874);
    if (!valid(ui) || word(ui+0xc)!=0x55be50 || !(word(ui+0x1f4)&2) || word(0x50dfc4) ||
        !valid(root) || word(root)!=0x574c08 || !valid(map) || word(map+0xc)!=0x531ea0)
        return false;

    auto enable=[&](unsigned p,unsigned mask) {
        const unsigned flags=word(p)|mask;
        std::memcpy(ram+p,&flags,4);
    };
    enable(map+0x84,1);       // EnableDrawing(true), like RunPlatformHudScreen
    enable(root+0x6c,0x10000); // PlatformHudScreen::Activate visibility
    enable(screen+0x120,2);   // ActionShowResources, consumed on the next HUD update
    return true;
}
}
