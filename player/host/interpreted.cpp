#include "disc_labels.hpp"
#include "disc_input.hpp"
#include "program.hpp"
#include "vector_programs.hpp"
#include <cstdio>
#include <cstring>

// The no-ISO build reconstructs the same block boundaries as translate.labels
// from the validated load segment. Guest callbacks can point at these labels
// even when there is no native function compiled for the destination.
void cttr::disc::index(std::span<const std::uint8_t> elf) {
    auto mark = [](std::uint32_t pc) {
        if (in_text(pc)) labels.set((pc - base) / 4);
    };
    auto segment = elf.subspan(0x1000, 0x4b12dc);
    auto word = [&](size_t i) {
        std::uint32_t w;
        std::memcpy(&w, segment.data() + i*4, 4);
        return w;
    };
    labels.reset();
    mark(base + 8);
    mark(0x30c4b8); // Same Multiplayer text draw continuation as translate.labels.
    for (size_t j = 0; j < segment.size()/4; ++j) mark(word(j));
    for (std::uint32_t i = 0; i < disc_words.size(); ++i) {
        const auto w = disc_words[i], pc = base + 4*i, op = w >> 26, rs = w >> 21 & 31, rt = w >> 16 & 31;
        if (!(i % 4096)) mark(pc);
        if (!op && ((w & 63) == 8 || (w & 63) == 9)) {
            mark(pc + 8);
            if (w == 0x03e00008) {
                auto j = i + 2;
                while (j < disc_words.size() && !disc_words[j]) ++j;
                mark(base + 4*j);
            }
        } else if (op == 2 || op == 3) {
            mark(pc + 8);
            mark((w & 0x3ffffff)*4);
        } else if ((op >= 4 && op <= 7) || (op >= 20 && op <= 23) ||
                   (op == 1 && rt < 4) || (op >= 16 && op <= 18 && rs == 8 && rt < 4)) {
            mark(pc + 8);
            mark(pc + 4 + 4*std::int16_t(w));
        } else if ((w & 0xfc00003f) == 12 || w == 0x42000018) {
            mark(pc + 4);
        } else if (op == 15 && (w & 65535) >= 0x10 && (w & 65535) <= 0x51) {
            for (unsigned j = 1; j <= 8; ++j) {
                const auto other = word(i+j), opcode = other >> 26;
                if (((other >> 21) & 31) != rt) continue;
                if (opcode == 13) mark((w << 16) | (other & 65535));
                if (opcode == 9 || opcode == 25) mark((w << 16) + std::int16_t(other));
            }
        }
    }
    std::fprintf(stderr, "[cttr] indexed %zu EE entry points from disc\n", labels.count());
}

void register_generated_code() { cttr::recomp::register_pages({}); }
void register_generated_vu() { cttr::vectors::install({}); }
