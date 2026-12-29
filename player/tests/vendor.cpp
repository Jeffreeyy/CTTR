// Offline regression for a completed objective with a live outfit prompt.
#include "native/vendor.hpp"
#include "native/scene_hud.hpp"
#include <cassert>
#include <vector>

int main() {
    std::vector<unsigned char> ram(0x2000000);
    auto put=[&](unsigned at,unsigned n) { std::memcpy(ram.data()+at,&n,4); };
    auto word=[&](unsigned at) { unsigned n; std::memcpy(&n,ram.data()+at,4); return n; };
    constexpr unsigned objective=0x800000,tasks=0x800100,end=tasks+13*4;
    constexpr unsigned manager=0x810000,talk=0x810100,wardrobe=0x820000,item=0x820100;
    constexpr unsigned reward=0x830000,scene=0x830100,close=0x830200,notice=0x830300;
    constexpr unsigned director=0x840000,script=0x840100,name=0x850000;
    auto run=[&]{ return cttr::vendor::resumeClosingScene(ram.data(),objective); };

    assert(!run());
    assert(!cttr::vendor::resumeClosingScene(ram.data(),0xfffffffc));
    put(objective,0x5359c8);
    put(objective+0xc,0x3cffc55c);
    put(objective+0x10,0x44f77711);
    put(objective+0x1c,tasks);
    put(objective+0x20,end);
    put(objective+0x30,end);
    put(0x50d870,manager);
    put(manager+0xc,0x531b48);
    put(manager+0x38,0x910000);
    put(manager+0x3c,talk);
    put(manager+0x40,0x920000);
    put(talk,0x64c84b7f);
    put(talk+4,0x0f738c94);
    put(talk+8,8);
    put(talk+12,1);
    put(tasks+9*4,reward);
    put(tasks+10*4,scene);
    put(tasks+11*4,close);
    put(tasks+12*4,notice);
    put(reward,0x531598);
    put(reward+4,0x05a863a7);
    put(reward+8,0x668f83a0);
    put(reward+12,1);
    put(scene,0x537e20);
    put(scene+4,name);
    std::strcpy(reinterpret_cast<char*>(ram.data()+name),"LevelNIS/NISMission11Completed");
    put(close,0x530db0);
    put(close+8,talk);
    put(close+12,0xffffffff);
    put(notice,0x530548);
    put(notice+4,0x2a0ce2);
    put(0x512258,director);
    put(director+0x54,script);
    put(0x512c70,wardrobe);
    put(wardrobe+4,0x562e98);
    put(wardrobe+8+44*4,item);
    put(item,0x562c08);
    put(item+0x18,0x05a863a7);
    put(item+0x1c,0x668f83a0);
    put(item+0x24,0x14);

    const auto original=ram;
    auto reject=[&](unsigned at,unsigned value) {
        const auto saved=word(at);
        put(at,value);
        assert(!run());
        assert(word(at)==value);
        put(at,saved);
        assert(ram==original);
    };
    reject(talk+12,0); // load alone
    reject(talk+12,0xffffffff); // already handled
    reject(talk+4,0xc196748c); // first meeting
    reject(manager+0x3c,0x2000000);
    reject(manager+0x40,0);
    reject(objective+0xc,0x3cffc55f); // next vendor
    reject(objective+0x30,tasks+7*4); // awaiting interaction
    reject(objective+0x30,tasks+8*4); // awaiting purchase decision
    reject(objective+0x1c,0xfffffff0);
    reject(item+0x24,0); // unowned
    reject(item+0x1c,0xa50eb576); // another outfit
    reject(script+0x10,2); // another scene in progress
    reject(scene+4,0x1fffffc);
    reject(name,0);
    reject(scene+8,1);
    reject(close+8,talk+16);
    reject(notice,0x531598); // no extra reward tasks

    assert(run());
    assert(word(talk+12)==0xffffffff);
    assert(word(objective+0x30)==tasks+10*4);
    assert(word(word(objective+0x30))==scene);
    assert(!run());
    // No other changes, including to inventory, money and mission flags.
    put(objective+0x30,end);
    assert(!run());
    put(talk+12,1);
    assert(ram==original);

    // Completing a blocking on-foot scene should restore drawing without
    // a pause/resume cycle. Keep the rest of the flags, including timers.
    constexpr unsigned hud=0x860000,root=0x870000,ui=0x880000,map=0x890000;
    put(hud,0x55aa48);
    put(hud+0x14,root);
    put(hud+0x30,2);
    put(hud+0x120,0x361c10);
    put(root,0x574c08);
    put(root+0x6c,0x65640200);
    put(0x512b68,ui);
    put(ui+0xc,0x55be50);
    put(ui+0x1f4,2);
    put(0x50d874,map);
    put(map+0xc,0x531ea0);
    put(map+0x84,0x80);
    put(director+0xc,0x5567c0);
    put(director+0x60,1);
    put(script,0x561b08);
    const auto hidden=ram;
    auto finish=[&] { return cttr::restoreSceneHud(ram.data(),hud,0); };
    auto ignore=[&](unsigned at,unsigned value) {
        const auto saved=word(at);
        put(at,value);
        assert(!finish());
        assert(word(at)==value);
        put(at,saved);
        assert(ram==hidden);
    };
    assert(!cttr::restoreSceneHud(ram.data(),hud,1)); // show the skip prompt
    assert(!cttr::restoreSceneHud(ram.data(),0xfffffff0,0));
    ignore(director+0x60,0);
    ignore(director+0x6c,1); // nonblocking tutorial
    ignore(script+0x10,1); // playing
    ignore(script+0x10,2); // skip requested, still playing
    ignore(hud+0x30,0);
    ignore(hud+0x30,3); // leaving gameplay
    ignore(hud,0x53d170); // unrelated screen
    ignore(ui+0x1f4,0); // HUD disabled
    ignore(0x50dfc4,1);
    ignore(0x50d874,0);
    ignore(map+0xc,0x531b48); // dialogue manager, not the radar
    ignore(hud+0x14,0x1fffffc);
    assert(finish());
    assert(word(map+0x84)==0x81);
    assert(word(root+0x6c)==0x65650200);
    assert(word(hud+0x120)==0x361c12);
    put(map+0x84,0x80);
    put(root+0x6c,0x65640200);
    put(hud+0x120,0x361c10);
    assert(ram==hidden);
}
