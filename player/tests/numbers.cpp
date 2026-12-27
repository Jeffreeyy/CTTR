#include "ps2/fpu.hpp"
#include <cstdio>

int main() {
    namespace fp = cttr::numbers;
    using fp::Word;
    int failed = 0;
    auto expect = [&](const char* op, Word got, Word want) {
        if (got == want) return;
        std::fprintf(stderr, "%s got %08x, expected %08x\n", op, got, want);
        ++failed;
    };
    Word flags = 0;
    expect("carry", fp::ee::add(flags, fp::kOne, fp::kOne), 0x40000000);
    expect("cancel", fp::sub(fp::kOne, fp::kOne), 0);
    expect("negative zero", fp::add(fp::kSign, fp::kSign), fp::kSign);
    expect("denormal", fp::mul(1, fp::kOne), 0);
    expect("finite exponent 255", fp::mul(0x7f800000, 0x3f000000), 0x7f000000);
    expect("saturate", fp::ee::mul(flags, fp::kAbs, 0x40000000), fp::kAbs);
    expect("overflow flag", flags, 0x8010);
    flags = 0;
    expect("invalid", fp::ee::div(flags, 0, 0), fp::kAbs);
    expect("invalid flag", flags, 0x20040);
    flags = 0;
    expect("divide by zero", fp::ee::div(flags, fp::kOne, fp::kSign), 0xffffffff);
    expect("divide flag", flags, 0x10020);
    flags = 0;
    expect("absolute square root", fp::ee::sqrt(flags, 0xc0800000), 0x40000000);
    expect("negative root flag", flags, 0x20040);
    expect("integer clamp", fp::to_fixed(0x4f000000, 0), fp::kAbs);
    expect("negative clamp", fp::to_fixed(0xcf000000, 0), fp::kSign);
    expect("vector max", fp::vu_max(0, 1), 1);
    expect("vector invalid", fp::rsqrt(fp::kOne, 0).invalid, 1);
    for (int scale : {0, 4, 12, 15})
        for (int n = -10000; n <= 10000; ++n)
            expect("fixed point", fp::to_fixed(fp::from_fixed(n, scale), scale), Word(n));
    return failed != 0;
}
