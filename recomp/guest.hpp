#pragma once
#include "program.hpp"
#include <cstring>

namespace cttr::recomp {
// Keep device and mirrored address semantics in the platform bus. Only take
// ownership of complete reads from the two directly mapped EE regions.
template<class T>
inline T read_guest(Address addr) {
    const std::uint8_t* src;
    if(addr<=ps2::kRamSize-sizeof(T))
        src=ps2::g_ram+addr;
    else if(addr-ps2::kScratchpadBase<=ps2::kScratchpadSize-sizeof(T))
        src=ps2::g_spr+(addr-ps2::kScratchpadBase);
    else {
        if constexpr(sizeof(T)==1) return ps2::slow_ld8(addr);
        if constexpr(sizeof(T)==2) return ps2::slow_ld16(addr);
        if constexpr(sizeof(T)==4) return ps2::slow_ld32(addr);
        if constexpr(sizeof(T)==8) return ps2::slow_ld64(addr);
    }
    T result;
    std::memcpy(&result,src,sizeof result);
    return result;
}
}
