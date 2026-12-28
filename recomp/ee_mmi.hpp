#pragma once

// Emotion Engine integer and multimedia operations shared by the CTTR
// translator and the live decoder. The CPU header supplies only register
// storage. Evaluate whole vectors before writing a potentially aliased rd.
#include "registers.hpp"

#include <bit>
#include <cstdint>
#include <initializer_list>

namespace cttr::mmi {
using cttr::machine::Cpu;
using cttr::machine::Reg128;
using In = const Reg128 &;

// Each pipeline holds two sign-extended words, even for unsigned products.
// Accumulation uses only the low 32 bits of each half and wraps at 64 bits.
inline uint64_t accumulator(const Cpu &c, unsigned pipe) {
    return (uint64_t(c.hi.w[2 * pipe]) << 32) | c.lo.w[2 * pipe];
}

inline void split(Cpu &c, unsigned pipe, uint64_t bits) {
    c.lo.sd[pipe] = int32_t(bits);
    c.hi.sd[pipe] = int32_t(bits >> 32);
}

inline uint64_t signed_product(uint32_t a, uint32_t b) {
    return uint64_t(int64_t(int32_t(a)) * int32_t(b));
}

inline void mult(Cpu &c, unsigned pipe, uint32_t a, uint32_t b) {
    split(c, pipe, signed_product(a, b));
}
inline void multu(Cpu &c, unsigned pipe, uint32_t a, uint32_t b) {
    split(c, pipe, uint64_t(a) * b);
}
inline void madd(Cpu &c, unsigned pipe, uint32_t a, uint32_t b) {
    split(c, pipe, accumulator(c, pipe) + signed_product(a, b));
}
inline void maddu(Cpu &c, unsigned pipe, uint32_t a, uint32_t b) {
    split(c, pipe, accumulator(c, pipe) + uint64_t(a) * b);
}

struct Division { int32_t quotient, remainder; };
inline Division divide(int32_t n, int32_t d) {
    if (!d) return {n < 0 ? 1 : -1, n};
    if (d == -1 && n == INT32_MIN) return {INT32_MIN, 0};
    return {n / d, n % d};
}
inline void div(Cpu &c, unsigned pipe, uint32_t a, uint32_t b) {
    const auto result = divide(int32_t(a), int32_t(b));
    c.lo.sd[pipe] = result.quotient;
    c.hi.sd[pipe] = result.remainder;
}
inline void divu(Cpu &c, unsigned pipe, uint32_t a, uint32_t b) {
    c.lo.sd[pipe] = b ? int32_t(a / b) : -1;
    c.hi.sd[pipe] = int32_t(b ? a % b : a);
}

inline void pdivw(Cpu &c, In a, In b) {
    for (unsigned p : {0u, 1u}) div(c, p, a.w[p * 2], b.w[p * 2]);
}
inline void pdivuw(Cpu &c, In a, In b) {
    for (unsigned p : {0u, 1u}) divu(c, p, a.w[p * 2], b.w[p * 2]);
}
inline void pdivbw(Cpu &c, In a, In b) {
    const int32_t divisor = b.sh[0];
    for (int i = 0; i < 4; ++i) {
        const auto result = divide(a.sw[i], divisor);
        c.lo.sw[i] = result.quotient;
        c.hi.sw[i] = result.remainder;
    }
}

enum class Product { Replace, Add, Subtract };
template<bool Signed, Product Mode>
inline void word_products(Cpu &c, Reg128 &d, In a, In b) {
    Reg128 result;
    for (unsigned p : {0u, 1u}) {
        const uint32_t x = a.w[p * 2], y = b.w[p * 2];
        uint64_t v = Signed ? signed_product(x, y) : uint64_t(x) * y;
        if constexpr (Mode == Product::Add) v = accumulator(c, p) + v;
        if constexpr (Mode == Product::Subtract) v = accumulator(c, p) - v;
        result.d[p] = v;
        split(c, p, v);
    }
    d = result;
}

inline void pmultw(Cpu &c, Reg128 &d, In a, In b) { word_products<true, Product::Replace>(c, d, a, b); }
inline void pmultuw(Cpu &c, Reg128 &d, In a, In b) { word_products<false, Product::Replace>(c, d, a, b); }
inline void pmadduw(Cpu &c, Reg128 &d, In a, In b) { word_products<false, Product::Add>(c, d, a, b); }
inline void pmaddw(Cpu &c, Reg128 &d, In a, In b, bool subtract) {
    if (subtract) word_products<true, Product::Subtract>(c, d, a, b);
    else word_products<true, Product::Add>(c, d, a, b);
}

// Packed halfword products use four pairs of words in LO0, HI0, LO1,
// HI1 order. The result register receives the first word of each pair.
inline void pmfhl(const Cpu &c, Reg128 &d, unsigned mode) {
    if (mode == 2) {
        for (unsigned p : {0u, 1u}) {
            const int64_t n = int64_t(accumulator(c, p));
            d.sd[p] = n > INT32_MAX ? INT32_MAX : n < INT32_MIN ? INT32_MIN : n;
        }
        return;
    }
    for (unsigned pair = 0; pair < 4; ++pair) {
        In bank = pair & 1 ? c.hi : c.lo;
        const auto word = pair & 2;
        if (mode < 2) {
            d.w[pair] = bank.w[word + mode];
        } else {
            for (unsigned k : {0u, 1u}) {
                int32_t n = bank.sw[word + k];
                if (mode == 4) n = n > INT16_MAX ? INT16_MAX : n < INT16_MIN ? INT16_MIN : n;
                d.h[pair * 2 + k] = uint16_t(n);
            }
        }
    }
}

inline void pmthl(Cpu &c, In a) {
    for (unsigned i : {0u, 2u}) {
        c.lo.w[i] = a.w[i];
        c.hi.w[i] = a.w[i + 1];
    }
}

inline void pmulth(Cpu &c, Reg128 &d, In a, In b, Product mode) {
    for (unsigned i = 0; i < 8; ++i) {
        auto &bank = i & 2 ? c.hi : c.lo;
        auto &word = bank.w[(i >> 2) * 2 + (i & 1)];
        const uint32_t product = uint32_t(int32_t(a.sh[i]) * b.sh[i]);
        switch (mode) {
        case Product::Replace: word = product; break;
        case Product::Add: word += product; break;
        case Product::Subtract: word -= product; break;
        }
    }
    pmfhl(c, d, 0);
}

inline void phmadh(Cpu &c, Reg128 &d, In a, In b, bool subtract) {
    for (unsigned i = 0; i < 8; i += 2) {
        auto &bank = i & 2 ? c.hi : c.lo;
        const unsigned word = (i >> 2) * 2;
        const uint32_t even = uint32_t(int32_t(a.sh[i]) * b.sh[i]);
        const uint32_t odd = uint32_t(int32_t(a.sh[i + 1]) * b.sh[i + 1]);
        bank.w[word] = subtract ? odd - even : odd + even;
        bank.w[word + 1] = subtract ? ~odd : odd;
    }
    pmfhl(c, d, 0);
}

// Unsigned vector operations implement wrapping arithmetic. Saturating
// operations use the signedness and lane width of the corresponding view.
inline void paddb(Reg128 &d, In a, In b) { d.ub16 = a.ub16 + b.ub16; }
inline void paddh(Reg128 &d, In a, In b) { d.uh8 = a.uh8 + b.uh8; }
inline void paddw(Reg128 &d, In a, In b) { d.uw4 = a.uw4 + b.uw4; }
inline void psubb(Reg128 &d, In a, In b) { d.ub16 = a.ub16 - b.ub16; }
inline void psubh(Reg128 &d, In a, In b) { d.uh8 = a.uh8 - b.uh8; }
inline void psubw(Reg128 &d, In a, In b) { d.uw4 = a.uw4 - b.uw4; }
inline void padsbh(Reg128 &d, In a, In b) {
    d.uh8 = __builtin_shufflevector(a.uh8 - b.uh8, a.uh8 + b.uh8, 0,1,2,3,12,13,14,15);
}

inline void paddsb(Reg128 &d, In a, In b) { d.sb16 = __builtin_elementwise_add_sat(a.sb16, b.sb16); }
inline void paddsh(Reg128 &d, In a, In b) { d.sh8 = __builtin_elementwise_add_sat(a.sh8, b.sh8); }
inline void paddsw(Reg128 &d, In a, In b) { d.sw4 = __builtin_elementwise_add_sat(a.sw4, b.sw4); }
inline void paddub(Reg128 &d, In a, In b) { d.ub16 = __builtin_elementwise_add_sat(a.ub16, b.ub16); }
inline void padduh(Reg128 &d, In a, In b) { d.uh8 = __builtin_elementwise_add_sat(a.uh8, b.uh8); }
inline void padduw(Reg128 &d, In a, In b) { d.uw4 = __builtin_elementwise_add_sat(a.uw4, b.uw4); }
inline void psubsb(Reg128 &d, In a, In b) { d.sb16 = __builtin_elementwise_sub_sat(a.sb16, b.sb16); }
inline void psubsh(Reg128 &d, In a, In b) { d.sh8 = __builtin_elementwise_sub_sat(a.sh8, b.sh8); }
inline void psubsw(Reg128 &d, In a, In b) { d.sw4 = __builtin_elementwise_sub_sat(a.sw4, b.sw4); }
inline void psubub(Reg128 &d, In a, In b) { d.ub16 = __builtin_elementwise_sub_sat(a.ub16, b.ub16); }
inline void psubuh(Reg128 &d, In a, In b) { d.uh8 = __builtin_elementwise_sub_sat(a.uh8, b.uh8); }
inline void psubuw(Reg128 &d, In a, In b) { d.uw4 = __builtin_elementwise_sub_sat(a.uw4, b.uw4); }

inline void pceqb(Reg128 &d, In a, In b) { d.sb16 = a.sb16 == b.sb16; }
inline void pceqh(Reg128 &d, In a, In b) { d.sh8 = a.sh8 == b.sh8; }
inline void pceqw(Reg128 &d, In a, In b) { d.sw4 = a.sw4 == b.sw4; }
inline void pcgtb(Reg128 &d, In a, In b) { d.sb16 = a.sb16 > b.sb16; }
inline void pcgth(Reg128 &d, In a, In b) { d.sh8 = a.sh8 > b.sh8; }
inline void pcgtw(Reg128 &d, In a, In b) { d.sw4 = a.sw4 > b.sw4; }
inline void pmaxh(Reg128 &d, In a, In b) { d.sh8 = __builtin_elementwise_max(a.sh8, b.sh8); }
inline void pmaxw(Reg128 &d, In a, In b) { d.sw4 = __builtin_elementwise_max(a.sw4, b.sw4); }
inline void pminh(Reg128 &d, In a, In b) { d.sh8 = __builtin_elementwise_min(a.sh8, b.sh8); }
inline void pminw(Reg128 &d, In a, In b) { d.sw4 = __builtin_elementwise_min(a.sw4, b.sw4); }
inline void pabsh(Reg128 &d, In b) {
    d.sh8 = __builtin_elementwise_max(b.sh8, __builtin_elementwise_sub_sat(cttr::machine::s16x8{}, b.sh8));
}
inline void pabsw(Reg128 &d, In b) {
    d.sw4 = __builtin_elementwise_max(b.sw4, __builtin_elementwise_sub_sat(cttr::machine::s32x4{}, b.sw4));
}

inline void pand(Reg128 &d, In a, In b) { d.ud2 = a.ud2 & b.ud2; }
inline void por(Reg128 &d, In a, In b) { d.ud2 = a.ud2 | b.ud2; }
inline void pxor(Reg128 &d, In a, In b) { d.ud2 = a.ud2 ^ b.ud2; }
inline void pnor(Reg128 &d, In a, In b) { d.ud2 = ~(a.ud2 | b.ud2); }

inline void psllh(Reg128 &d, In b, unsigned n) { d.uh8 = b.uh8 << (n & 15); }
inline void psrlh(Reg128 &d, In b, unsigned n) { d.uh8 = b.uh8 >> (n & 15); }
inline void psrah(Reg128 &d, In b, unsigned n) { d.sh8 = b.sh8 >> (n & 15); }
inline void psllw(Reg128 &d, In b, unsigned n) { d.uw4 = b.uw4 << (n & 31); }
inline void psrlw(Reg128 &d, In b, unsigned n) { d.uw4 = b.uw4 >> (n & 31); }
inline void psraw(Reg128 &d, In b, unsigned n) { d.sw4 = b.sw4 >> (n & 31); }

// Variable shifts take the even words and sign-extend both results.
inline void psllvw(Reg128 &d, In a, In b) {
    for (unsigned p : {0u, 1u}) d.sd[p] = int32_t(b.w[2*p] << (a.w[2*p] & 31));
}
inline void psrlvw(Reg128 &d, In a, In b) {
    for (unsigned p : {0u, 1u}) d.sd[p] = int32_t(b.w[2*p] >> (a.w[2*p] & 31));
}
inline void psravw(Reg128 &d, In a, In b) {
    for (unsigned p : {0u, 1u}) d.sd[p] = b.sw[2*p] >> (a.w[2*p] & 31);
}
inline void plzcw(Reg128 &d, In a) {
    for (unsigned i : {0u, 1u}) {
        const auto x = a.w[i];
        d.w[i] = (x >> 31 ? std::countl_one(x) : std::countl_zero(x)) - 1;
    }
}
inline void qfsrv(Reg128 &d, In a, In b, unsigned sa) {
    const unsigned shift = 8 * (sa & 15);
    if (!shift) { d = b; return; }
    const auto upper = std::bit_cast<__uint128_t>(a);
    const auto lower = std::bit_cast<__uint128_t>(b);
    d = std::bit_cast<Reg128>((lower >> shift) | (upper << (128 - shift)));
}

// The first input to a shuffle occupies indices [0, lane count). PEXT
// interleaves starting with rt, PPAC gathers the even lanes of rt then rs.
inline void pextlb(Reg128 &d, In a, In b) {
    d.ub16 = __builtin_shufflevector(b.ub16, a.ub16, 0,16,1,17,2,18,3,19,4,20,5,21,6,22,7,23);
}
inline void pextub(Reg128 &d, In a, In b) {
    d.ub16 = __builtin_shufflevector(b.ub16, a.ub16, 8,24,9,25,10,26,11,27,12,28,13,29,14,30,15,31);
}
inline void ppacb(Reg128 &d, In a, In b) {
    d.ub16 = __builtin_shufflevector(b.ub16, a.ub16, 0,2,4,6,8,10,12,14,16,18,20,22,24,26,28,30);
}
inline void pextlh(Reg128 &d, In a, In b) { d.uh8 = __builtin_shufflevector(b.uh8, a.uh8, 0,8,1,9,2,10,3,11); }
inline void pextuh(Reg128 &d, In a, In b) { d.uh8 = __builtin_shufflevector(b.uh8, a.uh8, 4,12,5,13,6,14,7,15); }
inline void ppach(Reg128 &d, In a, In b) { d.uh8 = __builtin_shufflevector(b.uh8, a.uh8, 0,2,4,6,8,10,12,14); }
inline void pextlw(Reg128 &d, In a, In b) { d.uw4 = __builtin_shufflevector(b.uw4, a.uw4, 0,4,1,5); }
inline void pextuw(Reg128 &d, In a, In b) { d.uw4 = __builtin_shufflevector(b.uw4, a.uw4, 2,6,3,7); }
inline void ppacw(Reg128 &d, In a, In b) { d.uw4 = __builtin_shufflevector(b.uw4, a.uw4, 0,2,4,6); }
inline void pinth(Reg128 &d, In a, In b) { d.uh8 = __builtin_shufflevector(b.uh8, a.uh8, 0,12,1,13,2,14,3,15); }
inline void pinteh(Reg128 &d, In a, In b) { d.uh8 = __builtin_shufflevector(b.uh8, a.uh8, 0,8,2,10,4,12,6,14); }
inline void pcpyld(Reg128 &d, In a, In b) { d.ud2 = __builtin_shufflevector(b.ud2, a.ud2, 0,2); }
inline void pcpyud(Reg128 &d, In a, In b) { d.ud2 = __builtin_shufflevector(a.ud2, b.ud2, 1,3); }
inline void pcpyh(Reg128 &d, In b) { d.uh8 = __builtin_shufflevector(b.uh8, b.uh8, 0,0,0,0,4,4,4,4); }
inline void pexch(Reg128 &d, In b) { d.uh8 = __builtin_shufflevector(b.uh8, b.uh8, 0,2,1,3,4,6,5,7); }
inline void pexcw(Reg128 &d, In b) { d.uw4 = __builtin_shufflevector(b.uw4, b.uw4, 0,2,1,3); }
inline void pexeh(Reg128 &d, In b) { d.uh8 = __builtin_shufflevector(b.uh8, b.uh8, 2,1,0,3,6,5,4,7); }
inline void pexew(Reg128 &d, In b) { d.uw4 = __builtin_shufflevector(b.uw4, b.uw4, 2,1,0,3); }
inline void prevh(Reg128 &d, In b) { d.uh8 = __builtin_shufflevector(b.uh8, b.uh8, 3,2,1,0,7,6,5,4); }
inline void prot3w(Reg128 &d, In b) { d.uw4 = __builtin_shufflevector(b.uw4, b.uw4, 1,2,0,3); }

inline void pext5(Reg128 &d, In b) {
    const auto x = b.uw4;
    d.uw4 = ((x & 0x001fu) << 3) | ((x & 0x03e0u) << 6) |
            ((x & 0x7c00u) << 9) | ((x & 0x8000u) << 16);
}
inline void ppac5(Reg128 &d, In b) {
    const auto x = b.uw4;
    d.uw4 = ((x >> 3) & 0x001fu) | ((x >> 6) & 0x03e0u) |
            ((x >> 9) & 0x7c00u) | ((x >> 16) & 0x8000u);
}
}  // namespace cttr::mmi
