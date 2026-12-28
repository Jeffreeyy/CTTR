#include "program.hpp"
#include <cstring>
#include <vector>

namespace cttr::recomp {
namespace {
Address physical(Address a) {
    switch (a>>28) {
        case 2: case 3: return a & 0x0fffffffu;
        case 8: case 9: case 10: case 11: return a & 0x1fffffffu;
        default: return a;
    }
}
struct Copy {
    Bytes destination;
    Image source;
    Address start;
    bool main;
};
}

bool map_elf(Image file, Bytes ram, Bytes scratch, Address& entry, Watch watch) {
    if (file.size()<52 || std::memcmp(file.data(),"\177ELF\1\1\1",7)) return false;
    auto half=[&](size_t i)->Address {return file[i] | (Address(file[i+1])<<8);};
    auto word=[&](size_t i)->Address {return half(i) | (half(i+2)<<16);};
    if (half(16)!=2 || half(18)!=8 || word(20)!=1 || half(40)!=52) return false;
    const Address pc=word(24), table=word(28), stride=half(42), count=half(44);
    if ((pc&3) || stride<32 || !count || table<52 ||
        size_t(table)+size_t(stride)*count>file.size()) return false;
    std::vector<Copy> plan;
    bool executable=false;
    for (size_t i=0;i<count;++i) {
        size_t h=table+i*stride;
        if (word(h)!=1) continue; // PT_LOAD
        const Address offset=word(h+4), va=word(h+8), bytes=word(h+16), size=word(h+20);
        const bool spr=va-cttr::machine::kScratchpadBase<cttr::machine::kScratchpadSize;
        const Address start=spr?va-cttr::machine::kScratchpadBase:physical(va);
        Bytes memory=spr?scratch:ram;
        if (bytes>size || size_t(offset)+bytes>file.size() || size_t(start)+size>memory.size())
            return false;
        if ((word(h+24)&1) && pc>=va && size_t(pc-va)+4<=bytes) executable=true;
        plan.push_back({memory.subspan(start,size),file.subspan(offset,bytes),start,!spr});
    }
    if (!executable) return false;
    // Overlapping BSS regions cannot wipe initialized data in a different segment.
    for (auto& op:plan) {
        auto tail=op.destination.subspan(op.source.size());
        if (!tail.empty()) std::memset(tail.data(),0,tail.size());
    }
    for (auto& op:plan) if (!op.source.empty()) {
        std::memcpy(op.destination.data(),op.source.data(),op.source.size());
        if (watch && op.main) watch(op.start,Address(op.source.size()),"boot:load_exec");
    }
    entry=pc;
    return true;
}
}
