#include "native/scene_animation.hpp"
#include <cassert>
#include <vector>

int main() {
    std::vector<unsigned char> ram(0x2000000);
    auto put=[&](unsigned at,unsigned n) { std::memcpy(ram.data()+at,&n,4); };
    auto word=[&](unsigned at) { unsigned n; std::memcpy(&n,ram.data()+at,4); return n; };
    constexpr unsigned controller=0x800000, animator=0x801000, puppet=0x802000;
    constexpr unsigned graph=0x803000, motion=0x804000, character=0x805000;
    constexpr unsigned player=0x806000, map=0x807000, director=0x808000;
    constexpr unsigned script=0x809000, dialogue=0x80a000;
    auto tick=[&] { return cttr::onFootAnimationState(ram.data(),controller,word(controller+0x11c)); };

    put(controller,animator);
    put(controller+0x14,0x54adb8);
    put(controller+0x118,graph);
    put(controller+0x11c,motion);
    put(controller+0x12c,1);
    put(graph,0x58de60);
    put(motion,0x58f9d8);
    put(motion+8,0x9e091348);
    put(motion+12,0xdb47e8bd);
    put(motion+0x10,graph);
    put(animator,0x5587a0);
    put(animator+0x18,puppet);
    put(animator+0x28,controller);
    put(animator+0x30,character);
    put(puppet,0x5935b0);
    put(character,0x5411e8);
    put(character+0xc,animator);
    put(character+0x44,player);
    put(character+0xc0,9);
    put(player,0x53ad10);
    put(player+0x14,character);
    put(player+0x18,0x810000);
    put(0x50d874,map);
    put(map+0xc,0x531ea0);
    put(map+0x44,player);
    put(0x512258,director);
    put(director+0xc,0x5567c0);
    put(director+0x54,script);
    put(script,0x561b08);
    put(0x50d870,dialogue);
    put(dialogue+0xc,0x531b48);

    // The last driver fades out while talking. A skip request can precede
    // scene cleanup, and the conversation can still own the player after it.
    put(dialogue+0x38,player);
    put(script+0x10,1);
    put(puppet+0x18,1);
    assert(tick()==motion);
    put(puppet+0x18,0);
    put(script+0x10,2);
    assert(tick()==motion);
    put(script+0x10,0);
    put(director+0x60,1);
    assert(tick()==motion);
    put(dialogue+0x38,0);
    assert(tick()==0);
    assert(word(controller+0x11c)==motion); // only the load result changes
    put(puppet+0x18,1); // the game's default state has installed a new driver
    assert(tick()==motion);
    put(puppet+0x18,0);

    auto keep=[&](unsigned at,unsigned value) {
        const unsigned saved=word(at);
        put(at,value);
        assert(tick()==motion);
        put(at,saved);
    };
    keep(puppet+0x18,2); // a crossfade
    keep(script+0x10,1);
    keep(script+0x10,2);
    keep(director+0x60,0);
    keep(controller+0x120,motion);
    keep(controller+0x124,motion); // queued transition
    keep(controller+0x12c,0);
    keep(motion+8,0xa4478d4c); // another action
    keep(motion+0x10,0);
    keep(character+0xc0,8);
    keep(player+0x18,0); // AI
    keep(map+0x44,player+0x130);
    keep(animator+0x28,0);
    keep(animator+0x18,0x1fffffc);
    keep(controller,0xffffffff);
    keep(director+0x54,0);
    assert(cttr::onFootAnimationState(ram.data(),0xfffffffc,motion)==motion);
    assert(cttr::onFootAnimationState(ram.data(),controller,0xfffffffc)==0xfffffffc);
}
