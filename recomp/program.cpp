#include "program.hpp"
#include <algorithm>
#include <bitset>
#include <cstring>

namespace cttr::recomp {
Program game;

bool Program::install(std::span<const Page> units) {
    std::bitset<capacity> occupied;
    for (const auto& unit:units) {
        if (unit.base>=cttr::machine::kRamSize || (unit.base&(page-1)) || !unit.function ||
            unit.entries.size()!=page/4 || unit.original.empty() ||
            unit.original.size()>page/4+1 || unit.original.size_bytes()>cttr::machine::kRamSize-unit.base ||
            occupied.test(unit.base>>shift)) return false;
        if (unit.original.size()<page/4 &&
            std::any_of(unit.entries.begin()+unit.original.size(),unit.entries.end(),
                        [](auto id){return id!=0;})) return false;
        occupied.set(unit.base>>shift);
    }
    origin=cttr::machine::kRamSize;
    limit=0;
    enabled=true;
    // Pages become callable only after matching the loaded image.
    pages.fill({});
    for (const auto& unit:units) {
        pages[unit.base>>shift].code=unit;
        origin=std::min(origin,unit.base);
        limit=std::max(limit,unit.base+page);
    }
    return true;
}

void Program::refresh(Image ram) {
    if (!enabled) return;
    for (auto& s:pages) {
        const auto& code=s.code;
        if (!code.function) continue;
        const auto n=code.original.size_bytes();
        s.live=code.base+n<=ram.size() && !std::memcmp(ram.data()+code.base,code.original.data(),n);
    }
}
}
