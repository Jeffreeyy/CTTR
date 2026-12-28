#pragma once
#include "cop2.hpp"
#include "vector_timing.hpp"
#include <bit>
#include <cfenv>
#include <cstdio>
#include <utility>
#if defined(__SSE2__)
#include <xmmintrin.h>
#endif

namespace cttr::vectors {
using namespace machine;
using vu::clip_value;
using vu::flags;

// The upper and lower words issue together. Four cycles must pass before
// a normal flag write is visible. Explicit writes can bypass older results.
template<class T> struct History {
    struct Entry { unsigned ready; T value; };
    std::array<Entry, 5> entries{};
    unsigned head = 0;
    void publish(unsigned when, T value) {
        head = (head + 1) % entries.size();
        entries[head] = {when, value};
    }
    T read(unsigned cycle) const {
        auto slot = head;
        while (entries[slot].ready > cycle)
            slot = slot ? slot - 1 : entries.size() - 1;
        return entries[slot].value;
    }
};

struct FlagPipe {
    struct Flags { unsigned mac, status; };
    History<Flags> arithmetic;
    History<unsigned> clipping;
    unsigned t = 4;
    unsigned next_q = 0, ready_q = 0;

    void start(const Vu0Regs &v) {
        arithmetic.publish(0, {v.mac, v.status});
        clipping.publish(0, v.clip);
    }
    unsigned mac() const { return arithmetic.read(t).mac; }
    unsigned status() const { return arithmetic.read(t).status; }
    unsigned clip() const { return clipping.read(t); }
    void set_mac(unsigned m, unsigned s) { arithmetic.publish(t+4, {m,s}); }
    void force_mac(unsigned m, unsigned s) { arithmetic.publish(t, {m,s}); }
    void set_clip(unsigned value, unsigned at) { clipping.publish(at+4, value); }

    void flush_q(Vu0Regs &v) {
        if (ready_q) v.q = next_q;
        ready_q = 0;
    }
    void sync_q(Vu0Regs &v) { if (t >= ready_q) flush_q(v); }
    unsigned begin_q(Vu0Regs &v) { flush_q(v); return v.q; }
    void end_q(Vu0Regs &v, unsigned previous, unsigned delay) {
        next_q = std::exchange(v.q, previous);
        ready_q = t + delay;
    }
};

// Compiled VU1 math truncates. Always restore the caller's mode when
// leaving a routine, including a graphics callback or an indirect jump.
struct RoundingScope {
#if defined(__SSE2__)
    static unsigned current() { return _mm_getcsr(); }
    static void set(unsigned mode) { _mm_setcsr(mode); }
    static unsigned truncate(unsigned mode) { return mode | _MM_ROUND_TOWARD_ZERO; }
#else
    static unsigned current() { return std::fegetround(); }
    static void set(unsigned mode) { std::fesetround(mode); }
    static unsigned truncate(unsigned) { return FE_TOWARDZERO; }
#endif
    unsigned csr = current();
    RoundingScope() { set(truncate(csr)); }
    explicit RoundingScope(unsigned mode) { set(mode); }
    ~RoundingScope() { set(csr); }
};

using v4u = u32x4;
inline v4u vload(const Reg128 &r) { return r.uw4; }
inline v4u vload_ptr(const void *src) {
    v4u result;
    std::memcpy(&result, src, 16);
    return result;
}
inline void vstore(Reg128 &r, v4u x) { r.uw4 = x; }
inline v4u vsplat(uint32_t x) { return {x,x,x,x}; }
inline v4u vsel(v4u a, v4u b, v4u mask) { return a ^ ((a ^ b) & mask); }
template<int X, int Y, int Z, int W> inline v4u vswz(v4u v) {
    return __builtin_shufflevector(v, v, X, Y, Z, W);
}
template<unsigned Mask> inline uint8_t *qword(uint8_t *data, unsigned address) {
    return data + (address & Mask)*16;
}

inline v4u vopaque(v4u v) {
    // Prevent folding a literal pair using the compiler's default rounding.
#if defined(__x86_64__)
    asm("" : "+x"(v));
#elif defined(__aarch64__)
    asm("" : "+w"(v));
#endif
    return v;
}

inline v4u vabs(v4u x) { return x & fp::kAbs; }
inline v4u finite(v4u bits) {
    auto magnitude = __builtin_elementwise_min(vabs(bits), vsplat(0x7f7fffff));
    return (bits & fp::kSign) | (magnitude & v4u(magnitude >= fp::unit));
}
inline f32x4 input(v4u x) { return std::bit_cast<f32x4>(finite(x)); }
inline v4u output(f32x4 x) { return finite(std::bit_cast<v4u>(x)); }
inline v4u vadd(v4u x, v4u y) { return output(input(x) + input(y)); }
inline v4u vsub(v4u x, v4u y) { return output(input(x) - input(y)); }
inline v4u vmul(v4u x, v4u y) { return output(input(x) * input(y)); }
inline v4u vmadd(v4u a, v4u x, v4u y) { return vadd(a, vmul(x, y)); }
inline v4u vmsub(v4u a, v4u x, v4u y) { return vsub(a, vmul(x, y)); }
inline s32x4 order(v4u x) {
    auto negative = v4u{} - (x >> 31);
    return s32x4((vabs(x) ^ negative) - negative);
}
inline v4u vmax(v4u x, v4u y) { return vsel(x, y, v4u(order(x) < order(y))); }
inline v4u vmin(v4u x, v4u y) { return vsel(x, y, v4u(order(x) > order(y))); }
inline v4u vftoi(v4u x, int scale) {
    for (unsigned i = 0; i < 4; ++i) x[i] = fp::to_fixed(x[i], scale);
    return x;
}
inline v4u vitof(v4u x, int scale) {
    for (unsigned i = 0; i < 4; ++i) x[i] = fp::from_fixed(int32_t(x[i]), scale);
    return x;
}
inline void flags(Vu0Regs &v, v4u x, unsigned mask) {
    Reg128 r;
    r.uw4 = x;
    vu::flags(v, r, mask);
}
[[gnu::noinline]] inline void vkick(unsigned csr, int unit, unsigned address) {
    RoundingScope host(csr);
    vu::kick(unit, address);
}

// Interpreted VU1 keeps the host rounding mode. Align significands as
// integers to retain a borrow even when the small term is many bits away.
inline unsigned normalized(unsigned x) {
    return (x & fp::kSign) | std::min(fp::flush(x) & fp::kAbs, 0x7f7fffffu);
}
inline unsigned truncated_sum(unsigned a, unsigned b) {
    a = normalized(a);
    b = normalized(b);
    if ((a & fp::kAbs) < (b & fp::kAbs)) std::swap(a,b);
    if (!(b & fp::kAbs)) return (a & fp::kAbs) ? a : a & b;
    auto gap = fp::exponent(a) - fp::exponent(b);
    bool subtract = (a ^ b) & fp::kSign;
    if (gap > 38) return a - unsigned(subtract);
    uint64_t full = uint64_t(fp::significand(a)) << gap;
    if (subtract) full -= fp::significand(b);
    else full += fp::significand(b);
    if (!full) return 0;
    int shift = int(std::bit_width(full)) - 24;
    auto mantissa = shift < 0 ? full << -shift : full >> shift;
    return normalized(fp::pack(a & fp::kSign, int(fp::exponent(b)) + shift, uint32_t(mantissa)));
}
inline unsigned truncated_product(unsigned a, unsigned b) {
    return normalized(fp::mul(normalized(a), normalized(b)));
}

void efu(Vu0Regs &r, unsigned op, unsigned reg, unsigned lane);
[[gnu::noinline]] inline void vefu(unsigned csr, Vu0Regs &v, unsigned op, unsigned reg, unsigned lane) {
    RoundingScope host(csr);
    efu(v, op, reg, lane);
}
} // namespace cttr::vectors
