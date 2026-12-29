#pragma once
#include "pause_page.hpp"
#include "registers.hpp"

namespace cttr::pause {
// SLUS-21191. PauseScreen routes directional input through 0x26a1b0.
// If the selected item changes, 0x26a248 plays front-end sound 1.
// Settings consumes its own navigation, so dispatch just that sound on
// the game thread. The game's sound manager owns the mix and volume.
inline bool beginMoveSound(machine::Cpu& cpu,const unsigned char* ram) {
    constexpr unsigned resume=0x233cb4,play=0x244138;
    if (!moveSoundPending || cpu.r[31].w[0]==resume) return false;
    moveSoundPending=false;
    if (!visible.active() || !page.load()) return false;
    auto word=[&](unsigned at){unsigned n;std::memcpy(&n,ram+at,4);return n;};
    const unsigned manager=word(0x512b68);
    if (word(play)!=0x27bdffe0 || manager<0x100000 || manager>0x2000000-412 ||
        (manager&3) || !word(manager+408) || !word(0x512c7c)) return false;

    // PauseScreen::Update has saved its caller's RA on the stack. Return
    // to the start of its register restores, including the original RA.
    machine::set32(cpu.r[4],manager);
    machine::set32(cpu.r[5],1);
    machine::set32(cpu.r[31],resume);
    cpu.pc=play;
    return true;
}
}
