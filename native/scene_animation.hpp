#pragma once
#include <cstring>

namespace cttr {
// SLUS-21191. A fade can remove the last animation driver at 0x42e698
// while the state machine still considers locomotion active. Movement then
// continues without anything updating the joints. At 0x1ca72c report no
// current state for this update so 0x1ca910 enters the graph's default
// state again. The game owns driver creation, blending and reference counts.
inline unsigned onFootAnimationState(const unsigned char* ram,unsigned controller,unsigned current) {
    auto valid=[](unsigned p) { return p>=0x600000 && p<=0x1fffe00 && !(p&3); };
    auto word=[&](unsigned p) { unsigned v; std::memcpy(&v,ram+p,4); return v; };
    if (!valid(current) || !valid(controller) || word(controller+0x14)!=0x54adb8) return current;
    const unsigned animator=word(controller);
    if (!valid(animator) || word(animator)!=0x5587a0 || word(animator+0x28)!=controller) return current;
    const unsigned puppet=word(animator+0x18);
    if (!valid(puppet) || word(puppet)!=0x5935b0 || word(puppet+0x18)!=0) return current;

    // Only the local player's normal on-foot graph. A new action, a
    // pending transition or a different actor must keep its own state.
    const unsigned graph=word(controller+0x118);
    if (!valid(graph) || word(graph)!=0x58de60 || word(current)!=0x58f9d8 ||
        word(current+0x10)!=graph || word(current+8)!=0x9e091348 || word(current+12)!=0xdb47e8bd ||
        word(controller+0x120) || word(controller+0x124) || word(controller+0x12c)!=1) return current;
    const unsigned character=word(animator+0x30);
    if (!valid(character) || word(character)!=0x5411e8 || word(character+0xc)!=animator ||
        !(word(character+0xc0)&1)) return current;
    const unsigned player=word(character+0x44), map=word(0x50d874);
    if (!valid(player) || word(player)!=0x53ad10 || word(player+0x14)!=character ||
        !word(player+0x18) || !valid(map) || word(map+0xc)!=0x531ea0 || word(map+0x44)!=player)
        return current;

    // A conversation can outlive the camera shot. Wait for both owners
    // to release the player, including after a skip or a chained scene.
    const unsigned director=word(0x512258), dialogue=word(0x50d870);
    if (!valid(director) || word(director+0xc)!=0x5567c0 || word(director+0x60)!=1 ||
        !valid(dialogue) || word(dialogue+0xc)!=0x531b48 || word(dialogue+0x38)) return current;
    const unsigned script=word(director+0x54);
    if (!valid(script) || word(script)!=0x561b08 || word(script+0x10)) return current;
    return 0;
}
}
