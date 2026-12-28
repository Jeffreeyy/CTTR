#pragma once
#include "registers.hpp"
#include "numbers.hpp"

namespace cttr::machine::vu {
inline bool lane(unsigned mask, unsigned i) { return mask & (8u >> i); }
inline void set_vi(Vu0Regs &v, unsigned i, uint32_t value) {
    if (i) v.vi[i] = uint16_t(value);
}
inline uint32_t rand_next(uint32_t state) {
    return ((state * 2) & 0x7fffff) | (((state >> 22) ^ (state >> 4)) & 1);
}

// MAC has four groups of XYZW bits. STATUS holds the current flags,
// sticky flags and the separate division status.
inline void flags(Vu0Regs &v, const Reg128 &result, unsigned mask) {
    unsigned mac = 0;
    for (unsigned i = 0; i != 4; ++i) {
        const unsigned bit = mask & (8 >> i);
        const uint32_t bits = result.w[i];
        if (!fp::exponent(bits)) mac |= bit;
        if (bits & fp::kSign) mac |= bit << 4;
        if ((bits & fp::kAbs) == fp::kAbs) mac |= bit << 12;
    }
    const unsigned current = bool(mac & 15) | (bool(mac & 240) << 1) | (bool(mac & 61440) << 3);
    v.mac = mac;
    v.status = (v.status & 0xff0) | current | (current << 6);
}

inline uint32_t clip_value(const Vu0Regs &v, const Reg128 &xyz, uint32_t w) {
    unsigned history = (v.clip << 6) & 0xffffff;
    int32_t limit = fp::key(w & fp::kAbs);
    for (unsigned i = 0; i != 3; ++i) {
        int32_t value = fp::key(xyz.w[i]);
        history |= (value > limit ? 1u : value < -limit ? 2u : 0u) << (2*i);
    }
    return history;
}
inline void clip(Vu0Regs &v, unsigned s, unsigned t) {
    v.clip = clip_value(v, v.vf[s], v.vf[t].w[3]);
}

inline void quotient(Vu0Regs &v, uint32_t result, unsigned error) {
    v.q = result;
    v.status = (v.status & ~48u) | error | (error << 6);
}
inline void div(Vu0Regs &v, uint32_t a, uint32_t b) {
    unsigned error = fp::exponent(b) ? 0 : fp::exponent(a) ? 32 : 16;
    quotient(v, fp::div(a, b).value, error);
}
inline void sqrt(Vu0Regs &v, uint32_t b) {
    quotient(v, fp::sqrt(b), fp::key(b) < 0 ? 16 : 0);
}
inline void rsqrt(Vu0Regs &v, uint32_t a, uint32_t b) {
    unsigned error = !fp::exponent(b) ? (fp::exponent(a) ? 32 : 16) : (b >> 31) * 16;
    quotient(v, fp::rsqrt(a, b).value, error);
}

// Evaluate all lanes against the old register file, including for a
// rotation or cross product with the destination aliased to an input.
inline constexpr unsigned accumulator = 32;
template<bool update = false>
inline void apply(Vu0Regs &v, unsigned mask, unsigned dst, auto evaluate) {
    auto &target = dst == accumulator ? v.acc : v.vf[dst];
    Reg128 next = target;
    for (unsigned i = 0; i < 4; ++i)
        if (lane(mask, i)) next.w[i] = evaluate(i);
    if constexpr (update) flags(v, next, mask);
    if (dst) target = next;
}

enum Arithmetic { add, sub, mul, madd, msub, max, mini };
template<Arithmetic op, class Operand>
inline void calculate(Vu0Regs &v, unsigned mask, unsigned dst, unsigned s, const Operand &operand) {
    apply<op != max && op != mini>(v, mask, dst, [&](unsigned i) {
        const uint32_t a = v.vf[s].w[i];
        uint32_t b;
        if constexpr (std::is_same_v<Operand, Reg128>) b = operand.w[i];
        else b = operand;
        if constexpr (op == max) return fp::vu_max(a, b);
        if constexpr (op == mini) return fp::vu_min(a, b);
        if constexpr (op == add) return fp::add(a, b);
        if constexpr (op == sub) return fp::sub(a, b);
        auto term = fp::mul(a, b);
        if constexpr (op == madd) return fp::add(v.acc.w[i], term);
        if constexpr (op == msub) return fp::sub(v.acc.w[i], term);
        return term;
    });
}
inline void cross(Vu0Regs &v, unsigned dst, unsigned s, unsigned t) {
    apply<true>(v, 14, dst, [&](unsigned i) {
        uint32_t ab = fp::mul(v.vf[s].w[(i+1)%3], v.vf[t].w[(i+2)%3]);
        return dst == accumulator ? ab : fp::sub(v.acc.w[i], ab);
    });
}
inline void mfir(Vu0Regs &v, unsigned m, unsigned t, unsigned s) {
    apply(v, m, t, [&](unsigned) { return uint32_t(int16_t(v.vi[s])); });
}
inline void move(Vu0Regs &v, unsigned m, unsigned t, unsigned s) {
    apply(v, m, t, [&](unsigned i) { return v.vf[s].w[i]; });
}
inline void mr32(Vu0Regs &v, unsigned m, unsigned t, unsigned s) {
    apply(v, m, t, [&](unsigned i) { return v.vf[s].w[(i+1)%4]; });
}
inline void abs(Vu0Regs &v, unsigned m, unsigned t, unsigned s) {
    apply(v, m, t, [&](unsigned i) { return v.vf[s].w[i] & fp::kAbs; });
}
inline void itof(Vu0Regs &v, unsigned m, unsigned t, unsigned s, int f) {
    apply(v, m, t, [&](unsigned i) { return fp::from_fixed(v.vf[s].sw[i], f); });
}
inline void ftoi(Vu0Regs &v, unsigned m, unsigned t, unsigned s, int f) {
    apply(v, m, t, [&](unsigned i) { return fp::to_fixed(v.vf[s].w[i], f); });
}
} // namespace cttr::machine::vu
