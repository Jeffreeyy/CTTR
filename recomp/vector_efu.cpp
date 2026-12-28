#include "vector_math.hpp"

namespace cttr::vectors {
namespace {
// Round the significand to 24 bits, keeping the exponent wide until the
// last operation. Division in the angle reduction needs the extra range.
double nearest(double n) {
    auto u = std::bit_cast<uint64_t>(n);
    constexpr uint64_t step = 1ull << 29;
    u += (step / 2 - 1) + ((u >> 29) & 1);
    return std::bit_cast<double>(u & ~(step - 1));
}

unsigned inverse(unsigned x) {
    if (!fp::exponent(x)) return (x & fp::kSign) | fp::kAbs;
    return fp::from_double(nearest(1 / fp::to_double(x)));
}
unsigned root(unsigned x) {
    double value = std::sqrt(fp::to_double(x & fp::kAbs));
    return fp::from_double(fp::exponent(x) % 2 ? nearest(value) : value);
}

// Accumulate odd powers in issue order. Reassociating terms here would
// skip the rounding at each multiply and add.
unsigned odd_series(unsigned x, std::initializer_list<unsigned> factors) {
    unsigned square = fp::mul(x, x), power = x;
    auto i = factors.begin();
    unsigned value = fp::mul(power, *i++);
    for (; i != factors.end(); ++i) {
        power = fp::mul(power, square);
        value = fp::add(value, fp::mul(*i, power));
    }
    return value;
}
unsigned angle(unsigned y, unsigned x) {
    unsigned sum = fp::add(y, x), diff = fp::sub(y, x);
    if (!fp::exponent(sum)) return ((sum ^ diff) & fp::kSign) | 0x7fc90fd7;
    unsigned arg = fp::from_double(fp::to_double(diff) * nearest(1 / fp::to_double(sum)));
    if (arg == 0xbf800000) return 0x33e60000;
    return fp::add(0x3f490fda, odd_series(arg, {0x3f7ffff5,0xbeaaa61c,0x3e4c40a6,0xbe0e6c63,
                                              0x3dc577df,0xbd6501c4,0x3cb31652,0xbb84d7e7}));
}
unsigned exponential(unsigned x) {
    constexpr unsigned factors[] = {0x3e7fffa8,0x3d0007f4,0x3b29d3ff,0x3933e553,0x36b63510,0x353961ac};
    unsigned power = fp::kOne, terms[6];
    for (unsigned i = 0; i != 6; ++i) {
        power = fp::mul(power, x);
        terms[i] = fp::mul(power, factors[i]);
    }
    unsigned even = fp::add(terms[1], terms[3]), odd = fp::add(terms[0], terms[2]);
    unsigned base = fp::add(fp::kOne, fp::add(odd, even));
    for (unsigned i : {4,5}) base = fp::add(base, terms[i]);
    unsigned square = fp::mul(base, base);
    return inverse(fp::mul(square, square));
}
} // namespace

void efu(Vu0Regs &v, unsigned op, unsigned reg, unsigned lane) {
    const auto &a = v.vf[reg].w;
    auto x = a[lane];
    if (op >= 0x70 && op <= 0x73) {
        unsigned length = fp::mul(a[0], a[0]);
        for (unsigned i : {1,2}) length = fp::add(length, fp::mul(a[i], a[i]));
        if (op & 2) length = root(length);
        v.p = (op & 1) ? inverse(length) : length;
        return;
    }
    switch (op) {
    case 0x74: case 0x75: v.p = angle(a[op - 0x73], a[0]); break;
    case 0x76: v.p = fp::add(fp::add(fp::add(a[0], a[1]), a[2]), a[3]); break;
    case 0x78: v.p = root(x); break;
    case 0x79: v.p = inverse(root(x)); break;
    case 0x7a: v.p = inverse(x); break;
    case 0x7c: v.p = odd_series(x, {fp::kOne,0xbe2aaaa4,0x3c08873e,0xb94fb222,0x362e9c14}); break;
    case 0x7d: v.p = angle(x, fp::kOne); break;
    case 0x7e: v.p = exponential(x); break;
    }
}
} // namespace cttr::vectors
