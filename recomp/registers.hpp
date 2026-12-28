#pragma once
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace cttr::machine {
// The multimedia instructions access each 128-bit register at several widths.
template<class T> using Packed = T __attribute__((vector_size(16)));
using u8x16 = Packed<uint8_t>;
using s8x16 = Packed<int8_t>;
using u16x8 = Packed<uint16_t>;
using s16x8 = Packed<int16_t>;
using u32x4 = Packed<uint32_t>;
using s32x4 = Packed<int32_t>;
using u64x2 = Packed<uint64_t>;
using s64x2 = Packed<int64_t>;
using f32x4 = Packed<float>;

union alignas(16) Reg128 {
    uint64_t d[2];
    int64_t sd[2];
    uint32_t w[4];
    int32_t sw[4];
    uint16_t h[8];
    int16_t sh[8];
    uint8_t b[16];
    int8_t sb[16];
    float f[4];
    u8x16 ub16;
    s8x16 sb16;
    u16x8 uh8;
    s16x8 sh8;
    u32x4 uw4;
    s32x4 sw4;
    u64x2 ud2;
    s64x2 sd2;
    f32x4 f4;
};

// These records also appear in existing CTTR quick saves. Do not put
// pointers, callbacks or translated page metadata in the register image.
struct Vu0Regs {
    Reg128 vf[32], acc;
    uint16_t vi[16];
    uint32_t q, p, i, r;
    uint32_t mac, status, clip, cmsar0, tpc;
};
struct Cpu {
    Reg128 r[32], hi, lo;
    uint32_t sa, pc;
    int32_t budget;
    uint32_t base;
    uint32_t f[32], facc, fcr31;
    Vu0Regs vu0;
    uint32_t cop0[32], pcr[2];
    uint64_t pcr_at;
};
static_assert(sizeof(Reg128) == 16 && sizeof(Vu0Regs) == 608);
static_assert(std::is_trivially_copyable_v<Cpu> && sizeof(Cpu) == 1456);
static_assert(offsetof(Cpu, vu0) == 704 && offsetof(Cpu, cop0) == 1312);

inline constexpr uint32_t kUnwind = 1, kFpuCondition = 1u << 23;
inline void set32(Reg128 &reg, uint32_t word) { reg.sd[0] = int32_t(word); }
inline void fpu_compare(Cpu &cpu, bool pass) {
    cpu.fcr31 = (cpu.fcr31 & ~kFpuCondition) | (pass ? kFpuCondition : 0);
}
} // namespace cttr::machine
