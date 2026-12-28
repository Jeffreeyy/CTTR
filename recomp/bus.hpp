#pragma once
#include "registers.hpp"
#include <cstring>

namespace cttr::machine {
inline constexpr uint32_t kRamSize = 32 * 1024 * 1024;
inline constexpr uint32_t kScratchpadBase = 0x70000000, kScratchpadSize = 16384;
extern uint8_t g_ram[], g_spr[];
extern bool g_watch_on;
void init_watch();
void watch_span(uint32_t address, uint32_t length, const char *source);
void unmapped_report();

template<class T> inline T load(const void *src) {
    T value;
    std::memcpy(&value, src, sizeof value);
    return value;
}
template<class T> inline void store(void *dst, const T &value) {
    std::memcpy(dst, &value, sizeof value);
}

// Only complete, contiguous transfers can skip the device bus. Mirrors
// can require an IOP synchronization even when the data lives in RAM.
template<class T> T bus_read(uint32_t address);
template<class T> void bus_write(uint32_t address, T value);

template<class T> inline T read_memory(uint32_t address) {
    if (address <= kRamSize - sizeof(T)) [[likely]] return load<T>(g_ram + address);
    uint32_t offset = address - kScratchpadBase;
    if (offset <= kScratchpadSize - sizeof(T)) return load<T>(g_spr + offset);
    return bus_read<T>(address);
}
template<class T> inline void write_memory(uint32_t address, T value) {
    if (address <= kRamSize - sizeof(T) && !g_watch_on) [[likely]]
        return store(g_ram + address, value);
    bus_write(address, value);
}

inline uint8_t ld8(uint32_t a) { return read_memory<uint8_t>(a); }
inline uint16_t ld16(uint32_t a) { return read_memory<uint16_t>(a); }
inline uint32_t ld32(uint32_t a) { return read_memory<uint32_t>(a); }
inline uint64_t ld64(uint32_t a) { return read_memory<uint64_t>(a); }
inline void ld128(uint32_t a, Reg128 &r) { r = read_memory<Reg128>(a); }
inline void st8(uint32_t a, uint8_t x) { write_memory(a, x); }
inline void st16(uint32_t a, uint16_t x) { write_memory(a, x); }
inline void st32(uint32_t a, uint32_t x) { write_memory(a, x); }
inline void st64(uint32_t a, uint64_t x) { write_memory(a, x); }
inline void st128(uint32_t a, const Reg128 &r) { write_memory(a, r); }

// Left/right instructions copy a byte range between an aligned bus word
// and one end of the register. A partial LWR leaves bits 32..63 intact.
template<class T, bool Left, bool Write>
inline void merge_word(auto &reg, uint32_t address) {
    constexpr unsigned size = sizeof(T);
    const unsigned offset = address % size;
    const unsigned count = Left ? offset + 1 : size - offset;
    const unsigned index = Left ? size - count : 0;
    T word = read_memory<T>(address - offset);
    auto *part = reinterpret_cast<uint8_t *>(&word) + (Left ? 0 : offset);
    if constexpr (Write) {
        std::memcpy(part, reg.b + index, count);
        write_memory(address - offset, word);
    } else {
        std::memcpy(reg.b + index, part, count);
        if (size == 4 && (Left || offset == 0)) set32(reg, reg.w[0]);
    }
}
inline void lwl(Reg128 &r, uint32_t a) { merge_word<uint32_t, true, false>(r, a); }
inline void lwr(Reg128 &r, uint32_t a) { merge_word<uint32_t, false, false>(r, a); }
inline void ldl(Reg128 &r, uint32_t a) { merge_word<uint64_t, true, false>(r, a); }
inline void ldr(Reg128 &r, uint32_t a) { merge_word<uint64_t, false, false>(r, a); }
inline void swl(const Reg128 &r, uint32_t a) { merge_word<uint32_t, true, true>(r, a); }
inline void swr(const Reg128 &r, uint32_t a) { merge_word<uint32_t, false, true>(r, a); }
inline void sdl(const Reg128 &r, uint32_t a) { merge_word<uint64_t, true, true>(r, a); }
inline void sdr(const Reg128 &r, uint32_t a) { merge_word<uint64_t, false, true>(r, a); }
} // namespace cttr::machine
