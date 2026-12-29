#pragma once
// CTTR's scalar arithmetic operates on bit patterns. The largest exponent
// is finite. Arithmetic flushes subnormals, while selection preserves them.
#include <bit>
#include <cmath>
#include <cstdint>
#include <utility>

namespace cttr::numbers {
using Word = uint32_t;
constexpr Word kSign = 1u << 31, kAbs = ~kSign, kOne = 0x3f800000, unit = 1u << 23;
inline Word exponent(Word n) { return (n & kAbs) >> 23; }
inline Word flush(Word n) { return (n & kAbs) < unit ? n & kSign : n; }
inline Word significand(Word n) { return (n & (unit - 1)) + unit; }
inline Word pack(Word sign, int biased, Word digits) {
    if (biased < 1) return sign;
    if (biased > 255) return sign | kAbs;
    return sign | (Word(biased) << 23) | (digits % unit);
}

// Keep products outside the storage range until after the accumulator add.
struct Number {
    Word sign, digits;
    int power;
    static Number read(Word bits) {
        const int e = int(exponent(bits));
        return {bits & kSign, e ? significand(bits) : 0u, e - 127};
    }
    Word encode(Word &flags) const {
        if (!digits) return sign;
        if (power > 128) flags |= 0x8010;
        return pack(sign, power + 127, digits);
    }
};

inline Number sum(Number a, Number b) {
    if (!a.digits && !b.digits) return {a.sign & b.sign, 0, 0};
    if (!a.digits) return b;
    if (!b.digits) return a;
    if (a.power < b.power || (a.power == b.power && a.digits < b.digits)) std::swap(a, b);
    const int gap = a.power - b.power;
    if (gap >= 25) return a;
    // The aligned adder retains one extra bit before normalization.
    const Word small = (b.digits * 2) >> gap;
    const Word raw = a.digits * 2 + (a.sign == b.sign ? small : 0u - small);
    if (!raw) return {};
    const int move = 25 - int(std::bit_width(raw));
    const Word normalized = move < 0 ? raw >> 1 : raw << move;
    return {a.sign, normalized / 2, a.power - move};
}

inline Number product(Word a, Word b, bool scalar) {
    Number x = Number::read(a), y = Number::read(b);
    const Word sign = x.sign ^ y.sign;
    if (!x.digits || !y.digits) return {sign, 0, 0};
    uint64_t full = uint64_t(x.digits) * y.digits;
    // COP1's asymmetric multiplier can lose one low bit on exact products.
    if (scalar && (b & 2)) --full;
    const int carry = int(full >> 47);
    return {sign, Word(full >> (23 + carry)), x.power + y.power + carry};
}

inline int32_t order_key(Word n) { return n & kSign ? -int32_t(n & kAbs) : int32_t(n); }
inline int32_t key(Word n) { return order_key(flush(n)); }
inline Word ordered(Word n) { return n & kSign ? ~n : n ^ kSign; }
inline Word max(Word a, Word b) { return ordered(a) > ordered(b) ? a : b; }
inline Word min(Word a, Word b) { return ordered(a) < ordered(b) ? a : b; }
inline Word vu_max(Word a, Word b) { return order_key(a) >= order_key(b) ? a : b; }
inline Word vu_min(Word a, Word b) { return order_key(a) <= order_key(b) ? a : b; }

inline double to_double(Word n) {
    // Widen the 23 fraction bits exactly and rebias the exponent. The
    // guest's exponent 255 is finite, and exponent zero is signed zero.
    const uint64_t sign = uint64_t(n & kSign) << 32;
    const uint64_t magnitude = n & kAbs;
    const uint64_t biased = magnitude < unit ? 0 : magnitude + 896ull * unit;
    return std::bit_cast<double>(sign | (biased << 29));
}
inline Word from_double(double n) {
    const auto bits = std::bit_cast<uint64_t>(n);
    const int biased = int((bits >> 52) & 2047) - 896;
    return pack(Word(bits >> 32) & kSign, biased, Word(bits >> 29));
}
inline Word to_fixed(Word n, int fraction) {
    const auto x = Number::read(n);
    const int power = x.power + fraction;
    if (!x.digits || power < 0) return 0;
    if (power >= 31) return x.sign ? kSign : kAbs;
    const Word magnitude = Word((uint64_t(x.digits) << power) >> 23);
    return x.sign ? 0u - magnitude : magnitude;
}
inline Word from_fixed(int32_t n, int fraction) {
    if (!n) return 0;
    const Word m = n < 0 ? 0u - Word(n) : Word(n);
    const int zeros = std::countl_zero(m);
    return pack(Word(n) & kSign, 158 - zeros - fraction, (m << zeros) >> 8);
}
inline Word cvt_s_w(Word n) { return from_fixed(int32_t(n), 0); }
inline Word cvt_w_s(Word n) { return to_fixed(n, 0); }

namespace ee {
inline Word add(Word &flags, Word a, Word b) { return sum(Number::read(a), Number::read(b)).encode(flags); }
inline Word sub(Word &flags, Word a, Word b) { return add(flags, a, b ^ kSign); }
inline Word mul(Word &flags, Word a, Word b) { return product(a, b, true).encode(flags); }
inline Word madd(Word &flags, Word acc, Word a, Word b) {
    return sum(Number::read(acc), product(a, b, true)).encode(flags);
}
inline Word msub(Word &flags, Word acc, Word a, Word b) { return madd(flags, acc, a ^ kSign, b); }

inline Word div(Word &flags, Word a, Word b) {
    const auto x = Number::read(a), y = Number::read(b);
    const Word sign = x.sign ^ y.sign;
    if (!y.digits) {
        flags |= x.digits ? 0x10020u : 0x20040u;
        return sign | kAbs;
    }
    if (!x.digits) return sign;
    const int low = x.digits < y.digits;
    const uint64_t numerator = uint64_t(x.digits) << (23 + low);
    Word q = Word(numerator / y.digits);
    const Word twice = 2 * Word(numerator % y.digits);
    q += twice > y.digits || (twice == y.digits && (q & 1));
    const int carry = int(q >> 24);
    return Number{sign, q >> carry, x.power - y.power - low + carry}.encode(flags);
}
inline Word sqrt(Word &flags, Word n) {
    const auto x = Number::read(n);
    if (!x.digits) return 0;
    if (x.sign) flags |= 0x20040;
    const uint64_t scaled = uint64_t(x.digits) << (23 + (x.power & 1));
    uint64_t root = uint64_t(std::sqrt(double(scaled)));
    // Compare against the exact midpoint between adjacent integer roots.
    root += scaled > root * (root + 1);
    return Word(((x.power >> 1) + 126) * unit + root);
}
inline Word rsqrt(Word &flags, Word a, Word b) {
    if (!exponent(b)) return div(flags, a, 0);
    const auto root = sqrt(flags, b);
    const auto reciprocal = div(flags, kOne, root);
    return product(a, reciprocal, false).encode(flags);
}
} // namespace ee

// Vector arithmetic uses the same adder but truncates the quotient and
// square root and leaves the scalar exception register alone.
inline Word add(Word a, Word b) { Word f = 0; return ee::add(f, a, b); }
inline Word sub(Word a, Word b) { return add(a, b ^ kSign); }
inline Word mul(Word a, Word b) { Word f = 0; return product(a, b, false).encode(f); }
struct Result { Word value; bool invalid; };
inline Result div(Word a, Word b) {
    if (!exponent(b)) return {((a ^ b) & kSign) | kAbs, true};
    return {from_double(to_double(a) / to_double(b)), false};
}
inline Word sqrt(Word n) { return from_double(std::sqrt(to_double(n & kAbs))); }
inline Result rsqrt(Word a, Word b) {
    if (!exponent(b)) return {(a & kSign) | kAbs, true};
    return {from_double(to_double(a) / std::sqrt(to_double(b & kAbs))), false};
}
} // namespace cttr::numbers
namespace cttr::machine { namespace fp = cttr::numbers; }
