#pragma once

#include "vector_math.hpp"
#include "vector_programs.hpp"

namespace cttr::vectors {

// Integer branches see the value before the preceding run of writes to
// the same register. At most four consecutive writes remain invisible.
struct BranchReads {
    uint64_t values = 0;
    unsigned reg = 0, shift = 0;

    void write(unsigned index, uint16_t old) {
        values = (values << 16) | old;
        shift = reg == index ? std::min(shift + 16, 48u) : 0;
        reg = index;
    }

    uint16_t get(const Vu0Regs &r, unsigned index) const {
        return index && reg == index ? uint16_t(values >> shift) : r.vi[index];
    }
};

// XGKICK starts a packet transfer. Consecutive stores can still fill in
// the tail of that packet while the GIF has already consumed its head.
struct Packet {
    unsigned address = 0, wait = 0, head = 0;

    void step(unsigned csr) {
        if (!wait) return;
        if (--wait == 0) vkick(csr, 1, address);
        else if (head) {
            vkick(csr, 1 | (head << vu::kKickHeadShift), address);
            head = 0;
        }
    }

    void finish(unsigned csr) {
        if (wait) vkick(csr, 1, address);
        wait = 0;
    }

    void start(unsigned csr, unsigned index, unsigned delay) {
        finish(csr);
        address = index;
        wait = delay;
        head = vu::kick_head(delay);
    }
};

template<unsigned Mask>
inline void merge(Reg128 &reg, v4u value) {
    constexpr v4u lanes{0u - bool(Mask & 8), 0u - bool(Mask & 4), 0u - bool(Mask & 2), 0u - bool(Mask & 1)};
    vstore(reg, vsel(vload(reg), value, lanes));
}

template<unsigned Mask>
inline void store(uint8_t *dest, v4u value) {
    Reg128 combined;
    if constexpr (Mask == 15) vstore(combined, value);
    else {
        std::memcpy(&combined, dest, 16);
        merge<Mask>(combined, value);
    }
    std::memcpy(dest, &combined, 16);
}

inline uint16_t load_half(const uint8_t *p) {
    uint16_t v;
    std::memcpy(&v, p, 2);
    return v;
}

inline bool limit(unsigned &rounds, int unit, unsigned entry) {
    if (++rounds < 1000000 && ((rounds & 255) || !vu::stopped())) return false;
    if (rounds >= 1000000) std::fprintf(stderr, "[cttr-vu] runaway VU%d at %04x\n", unit, entry);
    return true;
}
}  // namespace cttr::vectors
