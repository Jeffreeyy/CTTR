#pragma once
#include <cstdio>
#include <cstring>

namespace cttr::vendor {
// SLUS-21191. A save can have the Raiders objective marked complete
// (cursor == end) while park worker 22 still offers the outfit. Interact
// then locks the player, but the objective loop skips the only listener.
// Called on the EE just before that loop's end check at 0x12c7c8.
inline bool resumeClosingScene(unsigned char* ram, unsigned objective) {
    auto valid=[](unsigned p) { return p>=0x600000 && p<=0x1ffff00 && !(p&3); };
    auto word=[&](unsigned p) { unsigned v; std::memcpy(&v,ram+p,4); return v; };
    if (!valid(objective) || word(objective+0xc)!=0x3cffc55c ||
        word(objective+0x10)!=0x44f77711 || word(objective)!=0x5359c8) return false;
    const unsigned tasks=word(objective+0x1c), end=word(objective+0x20);
    if (!valid(tasks) || end!=tasks+13*4 || word(objective+0x30)!=end) return false;

    // Require a real interaction, including the two actors the native
    // scene will orient. Loading the save alone must never start a scene.
    const unsigned manager=word(0x50d870);
    if (!valid(manager) || word(manager+0xc)!=0x531b48 ||
        !valid(word(manager+0x38)) || !valid(word(manager+0x40))) return false;
    const unsigned talk=word(manager+0x3c);
    if (!valid(talk) || word(talk)!=0x64c84b7f || word(talk+8)!=8 || word(talk+12)!=1)
        return false;
    const unsigned line=word(talk+4);
    if (line<0x0f738c93 || line>0x0f738c95) return false;

    // Check the whole remaining sequence and the exact dialogue it retires.
    const unsigned reward=word(tasks+9*4), scene=word(tasks+10*4);
    const unsigned close=word(tasks+11*4), notice=word(tasks+12*4);
    constexpr char path[]="LevelNIS/NISMission11Completed";
    if (!valid(reward) || word(reward)!=0x531598 || word(reward+4)!=0x05a863a7 ||
        word(reward+8)!=0x668f83a0 || word(reward+12)!=1 ||
        !valid(scene) || word(scene)!=0x537e20 || word(scene+8)!=0 ||
        !valid(word(scene+4)) || std::memcmp(ram+word(scene+4),path,sizeof(path)) ||
        !valid(close) || word(close)!=0x530db0 || word(close+4)!=0 ||
        word(close+8)!=talk || word(close+12)!=0xffffffff ||
        !valid(notice) || word(notice)!=0x530548 || word(notice+4)!=0x2a0ce2) return false;

    const unsigned director=word(0x512258);
    if (!valid(director) || !valid(word(director+0x54)) ||
        word(word(director+0x54)+0x10)!=0) return false;

    // 0x27a400 sets bit 2 for an owned on-foot outfit. Never enter
    // the closing scene for a purchase still awaiting payment or unlock.
    const unsigned wardrobe=word(0x512c70);
    if (!valid(wardrobe) || word(wardrobe+4)!=0x562e98) return false;
    for (unsigned i=0;i<45;++i) {
        const unsigned item=word(wardrobe+8+4*i);
        if (!valid(item) || word(item)!=0x562c08 || word(item+0x18)!=word(reward+4) ||
            word(item+0x1c)!=word(reward+8)) continue;
        if (!(word(item+0x24)&4)) return false;

        // Consume the request as 0x1064f0 does. Resume immediately after
        // the unlock. The game runs the NIS, clears the vendor and returns
        // control through its normal completion path.
        const unsigned consumed=0xffffffff, cursor=tasks+10*4;
        std::memcpy(ram+talk+12,&consumed,4);
        std::memcpy(ram+objective+0x30,&cursor,4);
        std::fprintf(stderr,"[vendor] Resumed outfit vendor closing scene for an already owned outfit\n");
        return true;
    }
    return false;
}
}
